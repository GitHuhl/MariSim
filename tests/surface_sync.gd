extends Node
## The sea you see is the sea the ships float on:
##  - while the ship scene runs at a frame rate that isn't a multiple of the physics rate, every
##    displacing wave cascade on the GPU shows SimWorld.get_render_time(), every frame;
##  - the same after the graphics preset changes the size of the wave maps;
##  - the water as drawn (water.gdshader's own vertex stage, rendered top-down as heights)
##    matches SimWorld.get_ocean_height() 100, 300 and 700 m from the camera, and over a beach.
## Exit code 1 on failure. Run: godot4 --path . --fixed-fps 48 res://tests/surface_sync.tscn

const SCENE := preload("res://scenes/open_ocean.tscn")
const WATER_MAT := preload("res://assets/water/mat_water.tres")
const RUN_FRAMES := 24
const PROBE_PX := 2048

var scene : ShipScene
var probe := SubViewport.new()
var probe_camera := Camera3D.new()
var failures := 0

func _ready() -> void:
	scene = SCENE.instantiate()
	scene.vessel = ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster")
	scene.ship_waves_enabled = false
	add_child(scene)
	if scene.ship_id < 0:
		_check(false, "ship spawned")
		return _finish()
	scene.water.map_size = 256 # the waves don't depend on it; quicker on lavapipe
	scene.weather.set_preset(5) # gale
	scene.apply_weather()
	_run()

func _run() -> void:
	await _check_times()
	GraphicsQuality.apply_water(scene.water, GraphicsQuality.Level.LOW)
	await _check_times()
	scene.water.map_size = 256
	scene.water.mesh_quality = scene.water.MeshQuality.HIGH # whatever this machine's preset is
	# Freeze one moment: the physics sea is evaluated at the start of the last step.
	scene.set_process(false)
	scene.sim.step()
	scene.water.set_wave_time(scene.sim.get_time() - scene.sim.get_fixed_dt())
	scene.ship.visible = false
	for n in [scene.spray, scene.far, scene.wake]: n.visible = false
	WATER_MAT.set_shader_parameter(&"far_waves_rect", Vector4.ZERO)
	_setup_probe()
	for distance in [100.0, 300.0, 700.0]:
		await _check_surface("%d m from the camera" % distance, distance)
	scene.water.mesh_quality = scene.water.MeshQuality.LOW
	for distance in [100.0, 300.0, 700.0]:
		await _check_surface("%d m from the camera, low mesh" % distance, distance)
	scene.water.mesh_quality = scene.water.MeshQuality.HIGH
	_add_beach()
	await _check_surface("over a beach", 100.0)
	_finish()

# Every frame: what the GPU holds is the sea at the render time.
func _check_times() -> void:
	var rd := RenderingServer.get_rendering_device()
	var ocean := OceanSampler.new()
	var worst := 0.0
	var control := 0.0
	var uneven := 0.0
	var size : int = scene.water.map_size
	var last := 0.0
	for f in RUN_FRAMES:
		await get_tree().process_frame # emitted before _process: last frame's state
		if f < 4: continue
		var t : float = scene.sim.get_render_time()
		if f > 4: uneven = maxf(uneven, absf(t - last - scene.get_process_delta_time()))
		last = t
		if f % 5 != 0: continue
		for i in 2:
			var p : WaveCascadeParameters = scene.water.parameters[i]
			var gpu := rd.texture_get_data(scene.water.wave_generator.descriptors[&"displacement_map"].rid, i)
			worst = maxf(worst, _texture_error(gpu, ocean.compute_reference_displacement(p, size, p.time_offset + t)))
			control = maxf(control, _texture_error(gpu, ocean.compute_reference_displacement(p, size, p.time_offset + t + scene.sim.get_fixed_dt())))
	_check(uneven < 1e-6, "render time advances one frame per frame (off by %.4f ms at most)" % (1000.0 * uneven))
	_check(worst < 0.005, "GPU waves show the render time: %.2f%% RMS off at %d² (one physics step off would be %.2f%%)" % [100.0 * worst, size, 100.0 * control])
	_check(control > 2.0 * worst, "this check can tell one physics step apart")

func _texture_error(gpu : PackedByteArray, cpu : PackedFloat32Array) -> float:
	var e2 := 0.0
	var s2 := 0.0
	for k in range(0, cpu.size() / 3, 7):
		var c := cpu[k * 3 + 1]
		var e := gpu.decode_half(k * 8 + 2) - c
		e2 += e * e
		s2 += c * c
	return sqrt(e2 / s2)

# The water shader with its fragment stage replaced: draws world height as a colour.
func _setup_probe() -> void:
	var shader := Shader.new()
	var code : String = WATER_MAT.shader.code
	var vertex_end := code.find("/** Filter weights for a cubic B-spline. */")
	_check(vertex_end > 0 and code.contains("render_mode world_vertex_coords"), "water shader has the expected layout")
	shader.code = code.substr(0, vertex_end).replace("render_mode world_vertex_coords", "render_mode world_vertex_coords, unshaded, fog_disabled, cull_disabled") \
			+ "void fragment() { ALBEDO = vec3((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).y); }\n"
	var material : ShaderMaterial = WATER_MAT
	material.shader = shader
	probe.size = Vector2i(PROBE_PX, PROBE_PX)
	probe.use_hdr_2d = true
	probe.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	probe.msaa_3d = Viewport.MSAA_DISABLED
	probe_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	probe_camera.near = 1.0
	probe_camera.far = 2000.0
	probe_camera.rotation = Vector3(-PI * 0.5, 0.0, 0.0) # image top = -Z
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	probe_camera.environment = env
	add_child(probe)
	probe.add_child(probe_camera)
	probe_camera.current = true

# Heights drawn around the ship, seen from `distance` m away, against the physics sea there.
func _check_surface(what : String, distance : float) -> void:
	var at := scene.ship.transform.origin
	var eye := at + Vector3(distance, 0.0, 0.0)
	get_viewport().get_camera_3d().look_at_from_position(eye + Vector3(0.0, 30.0, 0.0), at)
	probe_camera.position = Vector3(eye.x, 1000.0, eye.z) # same distance fade as the real camera
	probe_camera.size = 2.0 * (distance + 60.0)
	for i in 5: await get_tree().process_frame # the water mesh follows on the engine's physics tick
	await RenderingServer.frame_post_draw
	var img := probe.get_texture().get_image()
	var origin := scene.sim.get_origin()
	var e2 := 0.0
	var pp := 0.0
	var dp := 0.0
	for i in 40:
		for j in 40:
			var x := at.x + (i - 19.5) * 2.5
			var z := at.z + (j - 19.5) * 2.5
			var px := (Vector2(x - eye.x, z - eye.z) / probe_camera.size + Vector2(0.5, 0.5)) * PROBE_PX - Vector2(0.5, 0.5)
			var c := Vector2i(px.floor())
			var f := px - Vector2(c)
			var drawn := lerpf(lerpf(img.get_pixelv(c).r, img.get_pixelv(c + Vector2i(1, 0)).r, f.x),
					lerpf(img.get_pixelv(c + Vector2i(0, 1)).r, img.get_pixelv(c + Vector2i(1, 1)).r, f.x), f.y)
			var felt : float = scene.sim.get_ocean_height(origin[0] + x, origin[2] + z)
			e2 += (drawn - felt) * (drawn - felt)
			pp += felt * felt
			dp += drawn * felt
	var gain := dp / pp
	# The far mesh is coarse and rounds crests off a little; what counts is that the gap can't be
	# seen: 1.2 mrad is about a pixel at 1080p.
	var rms := sqrt(e2 / 1600.0)
	_check(gain > 0.8 and gain < 1.05 and rms < 0.0012 * distance, "drawn sea = physics sea %s: %.0f%% of the height, %.2f m RMS apart (waves %.2f m RMS; limit %.2f m, a pixel)" % [
		what, 100.0 * gain, rms, sqrt(pp / 1600.0), 0.0012 * distance])

# A beach through the ship's position: 0 to 6 m deep over 60 m, land to the west.
func _add_beach() -> void:
	var o := scene.sim.get_origin()
	var x : float = o[0] + scene.ship.transform.origin.x
	var z : float = o[2] + scene.ship.transform.origin.z
	var field := WakeObstacles.new()
	field.setup(x - 200.0, z - 200.0, 2.0, 200, 200, 20.0)
	field.add_polygon(PackedFloat64Array([x - 200, z - 200, x - 20, z - 200, x - 20, z + 200, x - 200, z + 200]), WakeObstacles.BEACH, 1.0)
	field.finalize()
	field.slope_shore(WakeObstacles.BEACH, 60.0, 6.0)
	scene.sim.set_obstacles(field)
	var view := HarbourView.new()
	add_child(view)
	view.build(field)
	view.update(o)
	view.terrain.visible = false

func _check(ok : bool, what : String) -> void:
	print("surface_sync: %s %s" % ["PASS" if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> void:
	print("surface_sync: %s" % ("OK" if failures == 0 else "FAIL"))
	if failures > 0: push_error("surface_sync: the drawn sea is not the sea the ships float on")
	get_tree().quit(0 if failures == 0 else 1)
