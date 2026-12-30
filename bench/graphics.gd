extends SceneTree
## Graphics benchmark: the game's own scenes, on this machine's graphics card. Run it with
## `nix run <flake>#bench` (nix/bench.nix), which passes --fixed-fps 60 --disable-vsync: every
## frame then advances the game by exactly 1/60 s and is drawn as fast as the machine can, so
## two runs draw the same frames and only the time they take differs.
##
## Per scene and lighting preset it reports the time of a whole frame, the graphics card's time
## for the view itself, and the time in scripts and physics. It also times one wave layer
## update on its own, and counts how many of them the game runs per simulated second: the two
## multiplied are what the moving sea costs. The followed ship's own waves, one step a frame, are
## timed on their own too: on LOW's grid and the other presets', in open water and near a coast.
##
## With `--play SECONDS` (and without --fixed-fps) it runs both scenes in real time instead, as
## the game starts them on this machine, and reports the frame rate a player gets. That is lower
## than 1000 / frame time above when the machine can't hold 60: slow frames have more physics
## and more waves to catch up on.
##
## Results go to the file after `--out`, one `name <tab> value <tab> unit` per line.
## Other options (after `--`): --frames N, --warmup N, --level LOW|MEDIUM|HIGH,
## --scene ocean|harbour|waves (waves: only the wave timings).

const FPS := 60.0 # simulated frames per second (--fixed-fps)
const SIZE := Vector2i(1920, 1080) # rendered size, whatever the window manager does to the window
const LAYER_BATCH := 8 # wave layer updates per timed batch
const LAYER_SAMPLES := 30
const SCENES := { "ocean": "res://scenes/open_ocean.tscn", "harbour": "res://scenes/harbour_slice.tscn" }

var frames := 300
var warmup := 60
var play := 0.0 # s
var out_path := ""
var only_scene := ""
var only_level := ""
var lines := PackedStringArray()
var layer_updates := 0

## Notes when every other node has finished its _process: the time since the frame began is
## what the game's scripts and physics took.
class LastNode extends Node:
	var finished := 0
	func _init() -> void:
		process_priority = 1 << 30
	func _process(_delta : float) -> void:
		finished = Time.get_ticks_usec()


func _initialize() -> void:
	_run()

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	for i in range(0, args.size() - 1, 2):
		match args[i]:
			"--out": out_path = args[i + 1]
			"--frames": frames = int(args[i + 1])
			"--warmup": warmup = int(args[i + 1])
			"--play": play = float(args[i + 1])
			"--scene": only_scene = args[i + 1]
			"--level": only_level = args[i + 1]
	if RenderingServer.get_rendering_device() == null:
		push_error("bench: no RenderingDevice (needs Vulkan, not --headless)")
		return quit(1)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
	root.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_IGNORE
	root.content_scale_size = SIZE
	await process_frame
	print("graphics card: %s, %dx%d" % [RenderingServer.get_video_adapter_name(), SIZE.x, SIZE.y])

	for scene_name : String in SCENES:
		if not only_scene.is_empty() and scene_name != only_scene: continue
		if play > 0.0:
			if not await _play_scene(scene_name): return quit(1)
			continue
		for level : String in GraphicsQuality.Level.keys():
			if not only_level.is_empty() and level != only_level: continue
			if not await _bench_scene(scene_name, level): return quit(1)
	if play <= 0.0 and only_scene in ["", "waves"]:
		var sizes := {}
		for level : GraphicsQuality.Level in GraphicsQuality.Level.values():
			sizes[GraphicsQuality.wave_map_size(level)] = true
		for map_size : int in sizes: await _bench_wave_layer(map_size)
		await _bench_ship_waves()

	if not out_path.is_empty():
		var f := FileAccess.open(out_path, FileAccess.WRITE)
		if f == null:
			push_error("bench: can't write %s" % out_path)
			return quit(1)
		f.store_string("\n".join(lines) + "\n")
		f.close()
	quit(0)

func _report(what : String, value : float, unit : String) -> void:
	lines.append("%s\t%.4f\t%s" % [what, value, unit])

func _start_scene(scene_name : String) -> ShipScene:
	var scene : ShipScene = load(SCENES[scene_name]).instantiate()
	if scene_name == "ocean":
		# Not the ship last picked in the game's settings.
		scene.vessel = ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster")
	root.add_child(scene)
	if scene.ship_id < 0:
		push_error("bench: %s has no ship" % scene_name)
		return null
	# Full ahead. The order is moving from the scene into SimWorld; set() because a direct
	# assignment doesn't compile once the scene's variable is gone.
	if "throttle" in scene: scene.set("throttle", 1.0)
	else: scene.sim.set_body_controls(scene.ship_id, 1.0, 0.0)
	return scene

func _play_scene(scene_name : String) -> bool:
	var scene := _start_scene(scene_name)
	if scene == null: return false
	scene.graphics = GraphicsQuality.auto_level()
	scene.aa = GraphicsQuality.AA.AUTO
	scene.render_scale = 0.0
	scene.apply_graphics()
	for i in 20: await process_frame
	var ms := PackedFloat64Array()
	var start := Time.get_ticks_usec()
	var last := start
	while last - start < play * 1e6:
		await process_frame
		var now := Time.get_ticks_usec()
		ms.append((now - last) / 1000.0)
		last = now
	_report("play_%s" % scene_name, ms.size() / ((last - start) / 1e6), "fps")
	_report("play_%s_slowest_1pc" % scene_name, 1000.0 / _percentile(ms, 0.99), "fps")
	await _end_scene(scene)
	return true

func _bench_scene(scene_name : String, level : String) -> bool:
	var scene := _start_scene(scene_name)
	if scene == null: return false
	# As the G key does; not the player's saved lighting and anti-aliasing.
	scene.graphics = GraphicsQuality.Level[level]
	scene.aa = GraphicsQuality.AA.AUTO
	scene.render_scale = 0.0
	scene.apply_graphics()
	_count_layer_updates(scene.water.wave_generator)
	var last_node := LastNode.new()
	scene.add_child(last_node)
	var view := root.get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(view, true)
	for i in warmup: await process_frame # shader compilation, caches, GPU clocks

	var frame_ms := PackedFloat64Array()
	var gpu_ms := PackedFloat64Array()
	var script_ms := PackedFloat64Array()
	await process_frame
	layer_updates = 0
	var last := Time.get_ticks_usec()
	for i in frames:
		await process_frame # emitted at the start of a frame, before any node's _process
		var now := Time.get_ticks_usec()
		frame_ms.append((now - last) / 1000.0)
		script_ms.append((last_node.finished - last) / 1000.0)
		last = now
		gpu_ms.append(RenderingServer.viewport_get_measured_render_time_gpu(view))
	RenderingServer.viewport_set_measure_render_time(view, false)

	var name := "%s_%s" % [scene_name, level.to_lower()]
	_report(name + "_frame", _percentile(frame_ms, 0.5), "ms")
	_report(name + "_frame_slowest_1pc", _percentile(frame_ms, 0.99), "ms")
	_report(name + "_view_gpu", _percentile(gpu_ms, 0.5), "ms")
	_report(name + "_scripts", _percentile(script_ms, 0.5), "ms")
	_report(name + "_wave_layer_updates", layer_updates / (frames / FPS), "per s")
	await _end_scene(scene)
	return true

func _end_scene(scene : ShipScene) -> void:
	scene.queue_free()
	await process_frame
	await process_frame

## Counts the generator's updates by wrapping the first pass every wave layer update runs.
func _count_layer_updates(gen : WaveGenerator) -> void:
	var original : Callable = gen.pipelines[&'spectrum_modulate']
	gen.pipelines[&'spectrum_modulate'] = func(context, list, constants := PackedByteArray()):
		layer_updates += 1
		original.call(context, list, constants)

## Graphics card time of one wave layer update at this map size, with nothing else drawn.
func _bench_wave_layer(map_size : int) -> void:
	var rd := RenderingServer.get_rendering_device()
	var gen := WaveGenerator.new()
	gen.map_size = map_size
	root.add_child(gen)
	gen.init_gpu(2)
	var params : Array[WaveCascadeParameters] = [WaveCascadeParameters.new(), WaveCascadeParameters.new()]
	var ms := PackedFloat64Array()
	var last_frame := -1
	while ms.size() < LAYER_SAMPLES:
		await process_frame
		# Results come back a few frames later; each captured frame is read once.
		var captured := rd.get_captured_timestamps_frame()
		if captured != last_frame:
			last_frame = captured
			var begin := -1
			for i in rd.get_captured_timestamps_count():
				match rd.get_captured_timestamp_name(i):
					"bench waves begin": begin = rd.get_captured_timestamp_gpu_time(i)
					"bench waves end":
						if begin >= 0: ms.append((rd.get_captured_timestamp_gpu_time(i) - begin) / 1e6 / LAYER_BATCH)
		rd.capture_timestamp("bench waves begin")
		for k in LAYER_BATCH:
			params[k % 2].time += 1.0 / FPS
			var list := gen.context.compute_list_begin()
			gen._update(list, k % 2, params)
			gen.context.compute_list_end()
		rd.capture_timestamp("bench waves end")
	# 1024 keeps the name it had when every preset used it, to compare with older runs.
	var suffix := "" if map_size == 1024 else "_%d" % map_size
	_report("wave_layer_update_gpu" + suffix, _percentile(ms, 0.5), "ms")
	gen.queue_free()

## Graphics card time of one step of a ship's own waves.
func _bench_ship_waves() -> void:
	var rd := RenderingServer.get_rendering_device()
	for grid in [["low", 256, 1.0], ["high", 512, 0.5]]:
		for coast in [false, true]:
			var waves := WakeWaves.new()
			waves.setup(grid[1], grid[2], 1.0 / FPS, 200.0)
			# What a coastline costs is the four depths it makes the solver work at.
			if coast: waves.depth_levels = PackedFloat64Array([0.5, 2.0, 8.0, 200.0])
			var mark := "bench ship waves %s %s" % [grid[0], coast]
			var ms := PackedFloat64Array()
			var last_frame := -1
			while ms.size() < LAYER_SAMPLES:
				await process_frame
				var captured := rd.get_captured_timestamps_frame()
				if captured != last_frame:
					last_frame = captured
					var begin := -1
					for i in rd.get_captured_timestamps_count():
						var name := rd.get_captured_timestamp_name(i)
						if name == mark + " begin": begin = rd.get_captured_timestamp_gpu_time(i)
						elif name == mark + " end" and begin >= 0:
							ms.append((rd.get_captured_timestamp_gpu_time(i) - begin) / 1e6 / LAYER_BATCH)
				rd.capture_timestamp(mark + " begin")
				for k in LAYER_BATCH: waves.step([])
				rd.capture_timestamp(mark + " end")
			_report("ship_waves_%s_%s_gpu" % [grid[0], "coast" if coast else "sea"], _percentile(ms, 0.5), "ms")
			waves.free_resources()

func _percentile(values : PackedFloat64Array, p : float) -> float:
	var v := values.duplicate()
	v.sort()
	return v[clampi(int(p * v.size()), 0, v.size() - 1)]
