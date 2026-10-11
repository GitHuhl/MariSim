extends SceneTree
# Compares the GPU wave pipeline's displacement texture with OceanSampler's CPU reproduction,
# texel by texel. Needs a real RenderingDevice, so run it under Vulkan (marisim-smoke does,
# on lavapipe):  godot4 --path . --rendering-driver vulkan -s res://tests/ocean_gpu_vs_cpu.gd
#
# As a control it also scores a transposed CPU field; that must be far off, which shows the
# test can tell the right axis convention from the wrong one.

const MAP_SIZE := 256
const MAX_REL_RMS := 0.01 # RMS error / RMS signal, per channel

func _initialize() -> void:
	_run()

func _make_cascades() -> Array[WaveCascadeParameters]:
	# The two visible cascades of main.tscn, with fixed seeds.
	var a := WaveCascadeParameters.new()
	a.tile_length = Vector2(88, 88)
	a.wind_speed = 10.0
	a.wind_direction = 20.0
	a.fetch_length = 150.0
	a.swell = 0.8
	a.spread = 0.2
	a.detail = 1.0
	a.spectrum_seed = Vector2i(1234, -4321)
	a.time = 120.0

	var b := WaveCascadeParameters.new()
	b.tile_length = Vector2(57, 57)
	b.wind_speed = 5.0
	b.wind_direction = 15.0
	b.fetch_length = 150.0
	b.swell = 0.8
	b.spread = 0.4
	b.detail = 1.0
	b.spectrum_seed = Vector2i(-77, 905)
	b.time = 120.0 + PI
	return [a, b]

func _run() -> void:
	var rd := RenderingServer.get_rendering_device()
	if rd == null:
		push_error("ocean_gpu_vs_cpu: no RenderingDevice (run with --rendering-driver vulkan, not --headless)")
		quit(1)
		return

	var cascades := _make_cascades()
	var gen := WaveGenerator.new()
	gen.map_size = MAP_SIZE
	root.add_child(gen)
	# Dispatch from inside the frame loop, like the real scene does (from _process).
	await process_frame
	gen.init_gpu(cascades.size())
	var list := gen.context.compute_list_begin()
	for i in cascades.size():
		gen._update(list, i, cascades)
	gen.context.compute_list_end()
	await process_frame
	await process_frame

	var ocean := OceanSampler.new()
	var ok := true
	for i in cascades.size():
		var gpu := rd.texture_get_data(gen.descriptors[&'displacement_map'].rid, i)
		if gpu.size() != MAP_SIZE * MAP_SIZE * 8:
			push_error("ocean_gpu_vs_cpu: displacement readback failed (%d bytes)" % gpu.size())
			quit(1)
			return
		# The GPU receives time as a 32-bit float push constant.
		var t32 := PackedFloat32Array([cascades[i].time])[0]
		var cpu := ocean.compute_reference_displacement(cascades[i], MAP_SIZE, t32)
		var result := _compare(gpu, cpu)
		var control := _compare(gpu, _transposed(cpu))
		print("ocean_gpu_vs_cpu cascade %d: RMS error (x, h, z) = %.3f%% %.3f%% %.3f%%, max |err| %.1f mm, RMS height %.3f m; transposed control %.0f%%" % [
			i, 100 * result.rel[0], 100 * result.rel[1], 100 * result.rel[2], 1000 * result.max_err, result.rms_signal[1], 100 * control.rel[1]])
		for c in 3:
			if not (result.rel[c] < MAX_REL_RMS):
				ok = false
		if not (control.rel[1] > 0.5):
			ok = false

	gen.queue_free()
	if not ok:
		push_error("ocean_gpu_vs_cpu: CPU ocean does not match the GPU render")
		quit(1)
		return
	print("ocean_gpu_vs_cpu: OK")
	quit(0)

func _transposed(cpu: PackedFloat32Array) -> PackedFloat32Array:
	var out := PackedFloat32Array()
	out.resize(cpu.size())
	for b in MAP_SIZE:
		for a in MAP_SIZE:
			for c in 3:
				out[(b * MAP_SIZE + a) * 3 + c] = cpu[(a * MAP_SIZE + b) * 3 + c]
	return out

# gpu: RGBA16F texels; cpu: 3 floats per texel.
func _compare(gpu: PackedByteArray, cpu: PackedFloat32Array) -> Dictionary:
	var err := [0.0, 0.0, 0.0]
	var sig := [0.0, 0.0, 0.0]
	var max_err := 0.0
	for t in MAP_SIZE * MAP_SIZE:
		for c in 3:
			var g := gpu.decode_half(t * 8 + c * 2)
			var e := g - cpu[t * 3 + c]
			err[c] += e * e
			sig[c] += g * g
			max_err = maxf(max_err, absf(e))
	var n := float(MAP_SIZE * MAP_SIZE)
	var rel := []
	var rms_signal := []
	for c in 3:
		rel.append(sqrt(err[c] / sig[c]))
		rms_signal.append(sqrt(sig[c] / n))
	return { rel = rel, max_err = max_err, rms_signal = rms_signal }
