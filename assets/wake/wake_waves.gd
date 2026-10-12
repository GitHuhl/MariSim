class_name WakeWaves extends RefCounted
## Ship waves (Kelvin wake, bow/stern waves, radiated rings) on the GPU: the eWave solver of
## native/src/ocean/wake_sim.cpp as RenderingDevice compute passes. Same API shape as the CPU
## reference WakeWaveSim, so tests can drive both identically.
##
##   var waves := WakeWaves.new()
##   waves.setup(512, 0.5, 1.0 / 60.0, 200.0)
##   # each wave step:
##   waves.recenter(x, z)                      # world metres (doubles)
##   var src := sim.get_body_wake_sources(id, waves.cell)
##   waves.step([src.pressure], ramp, [src.turbulence])
##   # render: waves.texture (h, dh/dx, dh/dz) and waves.turbulence_texture (foam, bubbles,
##   # current x, z); texel (i, j) = world cell (origin_x + i, origin_z + j)
##
## The turbulence channel (native/src/ocean/turbulence.h) runs after the waves on the same
## grid. Obstacles (step 7): waves.set_obstacles(WakeObstacles) makes coastlines and
## structures reflect or absorb waves, shallow water slow them (blending solutions propagated
## at a few depths) and break them into foam.

const SHADER_DIR := 'res://assets/wake/shaders/'
const MAX_PATCHES := 32
const MAX_PATCH_CELLS := 1 << 19
const MAX_LEVELS := 4

var size := 0
var cell := 0.5
var dt := 1.0 / 60.0
var depth := 200.0
var gravity := 9.81
var sponge_fraction := 0.1
var sponge_rate := 3.0
var viscosity := 1e-3
# Turbulence channel (defaults as TurbulenceSettings).
var foam_life := 10.0
var bubble_life := 30.0
var current_life := 8.0
var diffusivity := 0.05
var wave_advection := 0.0 ## see native/src/ocean/turbulence.h
var max_foam := 3.0
var breaking_foam := 3.0
var absorbed_power := 0.2
var depth_levels := PackedFloat64Array() ## set by set_obstacles; empty: [depth]
var obstacles : WakeObstacles

var origin_x := 0 ## world cell index of texel (0, 0)
var origin_z := 0
var time := 0.0
var texture := Texture2DRD.new()
var turbulence_texture := Texture2DRD.new()

var _context : RenderingContext
var _pipelines := {}
var _buffers := {}
var _shift := Vector2i.ZERO
var _turbulence_flip := false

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
	_buffers.turb_a = c.create_storage_buffer(n * n * 16)
	_buffers.turb_b = c.create_storage_buffer(n * n * 16)
	_buffers.turb_info = c.create_storage_buffer(MAX_PATCHES * 32)
	_buffers.turb_data = c.create_storage_buffer(MAX_PATCH_CELLS * 20)
	_buffers.cells = c.create_storage_buffer(n * n * 16)
	_buffers.materials = c.create_storage_buffer(16 * 8)
	for k in MAX_LEVELS:
		_buffers['level_%d' % k] = c.create_storage_buffer(grid_bytes)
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
	var ttex := c.deletion_queue.push(c.device.texture_create(fmt, RDTextureView.new()))
	_buffers.turbulence = RenderingContext.Descriptor.new(ttex, RenderingDevice.UNIFORM_TYPE_IMAGE)
	turbulence_texture.texture_rd_rid = _buffers.turbulence.rid
	# Start from zero (fresh buffers may hold garbage on some drivers).
	var zeros := PackedByteArray()
	zeros.resize(n * n * 16)
	c.device.buffer_update(_buffers.turb_a.rid, 0, zeros.size(), zeros)
	c.device.buffer_update(_buffers.turb_b.rid, 0, zeros.size(), zeros)
	_turbulence_flip = false
	obstacles = null
	depth_levels = PackedFloat64Array()
	_set_obstacle_texture(PackedFloat32Array([depth, 1e4, 0.0, 0.0]), 1, 1)
	_build_pipelines()
	return true

## Coastline/structures/bathymetry (finalized WakeObstacles; null: open water) and the depths
## whose solutions are blended for the local dispersion (ascending, at most 4; default
## 0.5, 2, 8 m and the open-water depth). Resets the waves, like WakeWaveSim.set_depth_levels.
func set_obstacles(field : WakeObstacles, levels := PackedFloat64Array()) -> void:
	obstacles = field
	if field == null:
		depth_levels = levels
		_set_obstacle_texture(PackedFloat32Array([depth, 1e4, 0.0, 0.0]), 1, 1)
	else:
		depth_levels = levels if not levels.is_empty() else PackedFloat64Array([0.5, 2.0, 8.0, field.get_open_depth()])
		_set_obstacle_texture(field.get_texture_data(), field.get_width(), field.get_height())
		var mats := field.get_material_data()
		_context.device.buffer_update(_buffers.materials.rid, 0, mats.size() * 4, mats.to_byte_array())
	if depth_levels.size() > MAX_LEVELS: depth_levels.resize(MAX_LEVELS)
	var zeros := PackedByteArray()
	zeros.resize(size * size * 8)
	_context.device.buffer_update(_buffers.state.rid, 0, zeros.size(), zeros)
	origin_x = 0
	origin_z = 0
	_shift = Vector2i.ZERO
	_build_pipelines()

func _set_obstacle_texture(data : PackedFloat32Array, w : int, h : int) -> void:
	var fmt := RDTextureFormat.new()
	fmt.texture_type = RenderingDevice.TEXTURE_TYPE_2D
	fmt.format = RenderingDevice.DATA_FORMAT_R32G32B32A32_SFLOAT
	fmt.width = w
	fmt.height = h
	fmt.usage_bits = RenderingDevice.TEXTURE_USAGE_STORAGE_BIT | RenderingDevice.TEXTURE_USAGE_CAN_UPDATE_BIT
	var c := _context
	var tex := c.deletion_queue.push(c.device.texture_create(fmt, RDTextureView.new(), [data.to_byte_array()]))
	_buffers.obstacles = RenderingContext.Descriptor.new(tex, RenderingDevice.UNIFORM_TYPE_IMAGE)

func _build_pipelines() -> void:
	var c := _context
	var n := size
	var pre := c.load_shader(SHADER_DIR + 'wake_waves_pre.glsl')
	var fft := c.load_shader(SHADER_DIR + 'wake_waves_fft_rows.glsl')
	var transpose := c.load_shader(SHADER_DIR + 'wake_waves_transpose.glsl')
	var propagate := c.load_shader(SHADER_DIR + 'wake_waves_propagate.glsl')
	var post := c.load_shader(SHADER_DIR + 'wake_waves_post.glsl')
	var turb := c.load_shader(SHADER_DIR + 'wake_turbulence.glsl')
	var g := [ceili(n / 16.0), ceili(n / 16.0), 1]
	var b : Dictionary = _buffers
	_pipelines.pre = c.create_pipeline(g, [c.create_descriptor_set([b.state, b.work_a, b.patch_info, b.patch_depth, b.obstacles, b.materials, b.cells], pre)], pre)
	_pipelines.fft_a = c.create_pipeline([n, 1, 1], [c.create_descriptor_set([b.work_a], fft)], fft)
	_pipelines.fft_b = c.create_pipeline([n, 1, 1], [c.create_descriptor_set([b.work_b], fft)], fft)
	_pipelines.transpose_ab = c.create_pipeline(g, [c.create_descriptor_set([b.work_a, b.work_b], transpose)], transpose)
	_pipelines.propagate_ba = c.create_pipeline(g, [c.create_descriptor_set([b.work_b, b.work_a], propagate)], propagate)
	for k in MAX_LEVELS:
		var level : RenderingContext.Descriptor = b['level_%d' % k]
		_pipelines['transpose_level_%d' % k] = c.create_pipeline(g, [c.create_descriptor_set([b.work_a, level], transpose)], transpose)
		_pipelines['fft_level_%d' % k] = c.create_pipeline([n, 1, 1], [c.create_descriptor_set([level], fft)], fft)
	_pipelines.post = c.create_pipeline(g, [c.create_descriptor_set([b.level_0, b.level_1, b.level_2, b.level_3, b.cells, b.state, b.waves], post)], post)
	_pipelines.turb_ab = c.create_pipeline(g, [c.create_descriptor_set([b.turb_a, b.turb_b, b.state, b.turb_info, b.turb_data, b.turbulence, b.cells], turb)], turb)
	_pipelines.turb_ba = c.create_pipeline(g, [c.create_descriptor_set([b.turb_b, b.turb_a, b.state, b.turb_info, b.turb_data, b.turbulence, b.cells], turb)], turb)

## Scroll so the grid centre is within one cell of world (x, z). Same rule as WakeSim.
func recenter(x : float, z : float) -> void:
	var want_x := floori(x / cell) - size / 2
	var want_z := floori(z / cell) - size / 2
	_shift += Vector2i(want_x - origin_x, want_z - origin_z)
	origin_x = want_x
	origin_z = want_z

## One step of dt. patches: Dictionaries {x0, z0, width, height, depth} in world cells;
## turbulence_patches: {x0, z0, width, height, data} (5 floats per cell).
func step(patches : Array, source_scale := 1.0, turbulence_patches := []) -> void:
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

	var tinfo := PackedInt32Array()
	var tdata := PackedFloat32Array()
	var tcount := 0
	for p in turbulence_patches:
		if p.is_empty() or tcount >= MAX_PATCHES: continue
		var d : PackedFloat32Array = p.data
		if tdata.size() + d.size() > MAX_PATCH_CELLS * 5: continue
		tinfo.append_array([int(p.x0) - origin_x, int(p.z0) - origin_z, int(p.width), int(p.height), tdata.size() / 5, 0, 0, 0])
		tdata.append_array(d)
		tcount += 1
	if tcount > 0:
		rd.buffer_update(_buffers.turb_info.rid, 0, tinfo.size() * 4, tinfo.to_byte_array())
		rd.buffer_update(_buffers.turb_data.rid, 0, tdata.size() * 4, tdata.to_byte_array())

	var n := size
	var log2n := 0
	while (1 << log2n) < n: log2n += 1
	var forward := RenderingContext.create_push_constant([n, log2n, -1.0, 0])
	var inverse := RenderingContext.create_push_constant([n, log2n, 1.0, 0])
	var plain := RenderingContext.create_push_constant([n, 0, 0, 0])
	var c := _context
	var list := c.compute_list_begin()
	var levels := depth_levels if not depth_levels.is_empty() else PackedFloat64Array([depth])
	var nl := levels.size()
	var ld := [0.0, 0.0, 0.0, 0.0]
	for k in nl: ld[k] = float(levels[k])
	# Obstacle raster coordinates of grid cell 0's centre, in double here, float on the GPU.
	var fx := 0.0
	var fz := 0.0
	var ratio := 1.0
	var fw := 0
	var fh := 0
	if obstacles != null:
		var oc := obstacles.get_cell()
		fx = ((origin_x + 0.5) * cell - obstacles.get_origin_x()) / oc - 0.5
		fz = ((origin_z + 0.5) * cell - obstacles.get_origin_z()) / oc - 0.5
		ratio = cell / oc
		fw = obstacles.get_width()
		fh = obstacles.get_height()
	var open_depth := obstacles.get_open_depth() if obstacles != null else depth
	_pipelines.pre.call(c, list, RenderingContext.create_push_constant([n, _shift.x, _shift.y, count, dt, gravity, source_scale,
			maxf(1.0, sponge_fraction * n), sponge_rate, fx, fz, ratio, open_depth, fw, fh, nl] + ld))
	c.compute_list_add_barrier(list)
	# Forward 2D FFT: rows, transpose, rows (spectrum left transposed in work_b).
	_pipelines.fft_a.call(c, list, forward)
	c.compute_list_add_barrier(list)
	_pipelines.transpose_ab.call(c, list, plain)
	c.compute_list_add_barrier(list)
	_pipelines.fft_b.call(c, list, forward)
	c.compute_list_add_barrier(list)
	# Per depth level: propagate the spectrum (kept in work_b), then inverse 2D FFT (rows,
	# transpose, rows) into that level's buffer, back in the original orientation.
	for k in nl:
		_pipelines.propagate_ba.call(c, list, RenderingContext.create_push_constant([n, cell, dt, gravity, ld[k], viscosity, 0.0, 0.0]))
		c.compute_list_add_barrier(list)
		_pipelines.fft_a.call(c, list, inverse)
		c.compute_list_add_barrier(list)
		_pipelines['transpose_level_%d' % k].call(c, list, plain)
		c.compute_list_add_barrier(list)
		_pipelines['fft_level_%d' % k].call(c, list, inverse)
		c.compute_list_add_barrier(list)
	_pipelines.post.call(c, list, RenderingContext.create_push_constant([n, cell, 1.0 / (float(n) * n), nl]))
	c.compute_list_add_barrier(list)
	var turb : Callable = _pipelines.turb_ba if _turbulence_flip else _pipelines.turb_ab
	turb.call(c, list, RenderingContext.create_push_constant([n, _shift.x, _shift.y, tcount,
			dt, cell, diffusivity * dt / (cell * cell), wave_advection,
			exp(-dt / foam_life), exp(-dt / bubble_life), exp(-dt / current_life), max_foam,
			breaking_foam, absorbed_power, 1 if obstacles != null else 0, 0]))
	c.compute_list_end()
	_turbulence_flip = not _turbulence_flip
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

## Turbulence state (foam, bubbles, current x, current z per cell) read back. Slow; for tests.
func get_turbulence() -> PackedFloat32Array:
	var current : RenderingContext.Descriptor = _buffers.turb_a if not _turbulence_flip else _buffers.turb_b
	return _context.device.buffer_get_data(current.rid).to_float32_array()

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
	turbulence_texture.texture_rd_rid = RID()
	_context.free()
	_context = null
