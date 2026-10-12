class_name WakeWaves extends RefCounted
## Ship waves (Kelvin wake, bow/stern waves, radiated rings) on the GPU: the eWave solver of
## native/src/ocean/wake_sim.cpp as RenderingDevice compute passes. Same API shape as the CPU
## reference WakeWaveSim, so tests can drive both identically.
##
##   var waves := WakeWaves.new()
##   waves.setup(512, 0.5, 1.0 / 60.0, 200.0)
##   # each wave step:
##   waves.recenter(x, z)                      # world metres (doubles)
##   waves.step([sim.get_body_pressure_patch(id, waves.cell)], ramp)
##   # render: waves.texture (h, dh/dx, dh/dz); texel (i, j) = world cell (origin_x + i, origin_z + j)

const SHADER_DIR := 'res://assets/wake/shaders/'
const MAX_PATCHES := 32
const MAX_PATCH_CELLS := 1 << 19

var size := 0
var cell := 0.5
var dt := 1.0 / 60.0
var depth := 200.0
var gravity := 9.81
var sponge_fraction := 0.1
var sponge_rate := 3.0
var viscosity := 1e-3

var origin_x := 0 ## world cell index of texel (0, 0)
var origin_z := 0
var time := 0.0
var texture := Texture2DRD.new()

var _context : RenderingContext
var _pipelines := {}
var _buffers := {}
var _shift := Vector2i.ZERO

func setup(n : int, cell_size : float, step_dt : float, water_depth : float) -> bool:
	if n < 16 or n > 1024 or (n & (n - 1)) != 0 or cell_size <= 0.0 or step_dt <= 0.0:
		push_error("WakeWaves: size must be a power of two in [16, 1024]; cell and dt positive")
		return false
	size = n
	cell = cell_size
	dt = step_dt
	depth = water_depth
	time = 0.0
	_context = RenderingContext.create(RenderingServer.get_rendering_device())
	var c := _context
	var grid_bytes := n * n * 8
	_buffers.state = c.create_storage_buffer(grid_bytes)
	_buffers.work_a = c.create_storage_buffer(grid_bytes)
	_buffers.work_b = c.create_storage_buffer(grid_bytes)
	_buffers.patch_info = c.create_storage_buffer(MAX_PATCHES * 32)
	_buffers.patch_depth = c.create_storage_buffer(MAX_PATCH_CELLS * 4)
	# A plain 2D texture (RenderingContext.create_texture only makes 2D arrays; Texture2DRD needs 2D).
	var fmt := RDTextureFormat.new()
	fmt.texture_type = RenderingDevice.TEXTURE_TYPE_2D
	fmt.format = RenderingDevice.DATA_FORMAT_R32G32B32A32_SFLOAT
	fmt.width = n
	fmt.height = n
	fmt.usage_bits = RenderingDevice.TEXTURE_USAGE_STORAGE_BIT | RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
	var tex := c.deletion_queue.push(c.device.texture_create(fmt, RDTextureView.new()))
	_buffers.waves = RenderingContext.Descriptor.new(tex, RenderingDevice.UNIFORM_TYPE_IMAGE)
	texture.texture_rd_rid = _buffers.waves.rid

	var pre := c.load_shader(SHADER_DIR + 'wake_waves_pre.glsl')
	var fft := c.load_shader(SHADER_DIR + 'wake_waves_fft_rows.glsl')
	var transpose := c.load_shader(SHADER_DIR + 'wake_waves_transpose.glsl')
	var propagate := c.load_shader(SHADER_DIR + 'wake_waves_propagate.glsl')
	var post := c.load_shader(SHADER_DIR + 'wake_waves_post.glsl')
	var g := [ceili(n / 16.0), ceili(n / 16.0), 1]
	var b : Dictionary = _buffers
	_pipelines.pre = c.create_pipeline(g, [c.create_descriptor_set([b.state, b.work_a, b.patch_info, b.patch_depth], pre)], pre)
	_pipelines.fft_a = c.create_pipeline([n, 1, 1], [c.create_descriptor_set([b.work_a], fft)], fft)
	_pipelines.fft_b = c.create_pipeline([n, 1, 1], [c.create_descriptor_set([b.work_b], fft)], fft)
	_pipelines.transpose_ab = c.create_pipeline(g, [c.create_descriptor_set([b.work_a, b.work_b], transpose)], transpose)
	_pipelines.propagate_ba = c.create_pipeline(g, [c.create_descriptor_set([b.work_b, b.work_a], propagate)], propagate)
	_pipelines.post = c.create_pipeline(g, [c.create_descriptor_set([b.work_b, b.state, b.waves], post)], post)
	return true

## Scroll so the grid centre is within one cell of world (x, z). Same rule as WakeSim.
func recenter(x : float, z : float) -> void:
	var want_x := floori(x / cell) - size / 2
	var want_z := floori(z / cell) - size / 2
	_shift += Vector2i(want_x - origin_x, want_z - origin_z)
	origin_x = want_x
	origin_z = want_z

## One step of dt. patches: Dictionaries {x0, z0, width, height, depth} in world cells.
func step(patches : Array, source_scale := 1.0) -> void:
	var info := PackedInt32Array()
	var depths := PackedFloat32Array()
	var count := 0
	for p in patches:
		if p.is_empty() or count >= MAX_PATCHES: continue
		var d : PackedFloat32Array = p.depth
		if depths.size() + d.size() > MAX_PATCH_CELLS: continue
		info.append_array([int(p.x0) - origin_x, int(p.z0) - origin_z, int(p.width), int(p.height), depths.size(), 0, 0, 0])
		depths.append_array(d)
		count += 1
	var rd := _context.device
	if count > 0:
		rd.buffer_update(_buffers.patch_info.rid, 0, info.size() * 4, info.to_byte_array())
		rd.buffer_update(_buffers.patch_depth.rid, 0, depths.size() * 4, depths.to_byte_array())

	var n := size
	var log2n := 0
	while (1 << log2n) < n: log2n += 1
	var forward := RenderingContext.create_push_constant([n, log2n, -1.0, 0])
	var inverse := RenderingContext.create_push_constant([n, log2n, 1.0, 0])
	var plain := RenderingContext.create_push_constant([n, 0, 0, 0])
	var c := _context
	var list := c.compute_list_begin()
	_pipelines.pre.call(c, list, RenderingContext.create_push_constant([n, _shift.x, _shift.y, count, dt, gravity, source_scale, maxf(1.0, sponge_fraction * n), sponge_rate]))
	c.compute_list_add_barrier(list)
	# Forward 2D FFT: rows, transpose, rows (spectrum left transposed in work_b).
	_pipelines.fft_a.call(c, list, forward)
	c.compute_list_add_barrier(list)
	_pipelines.transpose_ab.call(c, list, plain)
	c.compute_list_add_barrier(list)
	_pipelines.fft_b.call(c, list, forward)
	c.compute_list_add_barrier(list)
	_pipelines.propagate_ba.call(c, list, RenderingContext.create_push_constant([n, cell, dt, gravity, depth, viscosity, 0.0, 0.0]))
	c.compute_list_add_barrier(list)
	# Inverse 2D FFT: rows, transpose, rows (back to the original orientation in work_b).
	_pipelines.fft_a.call(c, list, inverse)
	c.compute_list_add_barrier(list)
	_pipelines.transpose_ab.call(c, list, plain)
	c.compute_list_add_barrier(list)
	_pipelines.fft_b.call(c, list, inverse)
	c.compute_list_add_barrier(list)
	_pipelines.post.call(c, list, RenderingContext.create_push_constant([n, cell, 1.0 / (float(n) * n), 0.0]))
	c.compute_list_end()
	_shift = Vector2i.ZERO
	time += dt

## Heights (row-major, size x size) read back from the GPU. Slow; for tests and tools.
func get_heights() -> PackedFloat32Array:
	var raw := _context.device.buffer_get_data(_buffers.state.rid)
	var hp := raw.to_float32_array()
	var out := PackedFloat32Array()
	out.resize(size * size)
	for i in size * size: out[i] = hp[2 * i]
	return out

## Render-space rectangle of the texture: (min x, min z, size, size), given the floating origin.
func render_rect(origin_world_x : float, origin_world_z : float) -> Vector4:
	return Vector4(origin_x * cell - origin_world_x, origin_z * cell - origin_world_z, size * cell, size * cell)

func _notification(what : int) -> void:
	# Inline: methods can't be called on self while the script instance is being deleted.
	if what == NOTIFICATION_PREDELETE and _context != null:
		_context.free()
		_context = null

func free_resources() -> void:
	if _context == null: return
	texture.texture_rd_rid = RID()
	_context.free()
	_context = null
