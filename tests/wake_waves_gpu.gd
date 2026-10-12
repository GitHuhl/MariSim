extends SceneTree
## Ship-wave solver on the GPU (WakeWaves) against the CPU reference (WakeWaveSim): the same
## Wigley hull sails at 3 m/s for 35 s on both; the height fields must agree, and the GPU wake
## must show Kelvin's angle and the deep-water transverse wavelength. The turbulence channel
## (foam source along the hull, a jet aft, carried by the waves) must agree too. Needs Vulkan:
##   godot4 --path . --rendering-driver vulkan -s res://tests/wake_waves_gpu.gd

const N := 256
const CELL := 0.4 # 102 m grid
const DT := 0.04
const DEPTH := 1000.0
const U := 3.0
const SECONDS := 35.0
const STEPS_PER_FRAME := 25

var cpu := WakeWaveSim.new()
var gpu := WakeWaves.new()
var x := 0.3
var z := 0.0
var steps_done := 0
var done := false

func _initialize() -> void:
	if RenderingServer.get_rendering_device() == null:
		push_error("wake_waves_gpu: needs a RenderingDevice (vulkan, not --headless)")
		quit(1)
		return
	cpu.setup(N, CELL, DT, DEPTH)
	gpu.setup(N, CELL, DT, DEPTH)
	# Exercise the waves' surface velocity in the turbulence channel (off by default).
	cpu.set_wave_advection(1.0)
	gpu.wave_advection = 1.0

func _process(_delta : float) -> bool:
	var total := int(SECONDS / DT)
	for k in STEPS_PER_FRAME:
		if steps_done >= total: break
		z -= U * DT
		var r := minf(1.0, steps_done * DT / 2.0)
		var ramp := r * r * (3.0 - 2.0 * r)
		cpu.recenter(x, z + 0.25 * N * CELL)
		gpu.recenter(x, z + 0.25 * N * CELL)
		var patch := WakeWaveSim.make_hull_patch(x, z, 12.0, 3.0, 0.4, CELL)
		var turb := _turbulence_patch(x, z)
		cpu.step([patch], ramp, [turb])
		gpu.step([patch], ramp, [turb])
		steps_done += 1
	if steps_done < total or done: return false
	done = true
	_check()
	return false

# A 4 m x 14 m block around the hull: foam 1/s, bubbles 0.5/s, current relaxing (2/s) toward
# 1.5 m/s aft (+z).
func _turbulence_patch(px : float, pz : float) -> Dictionary:
	var w := int(4.0 / CELL)
	var h := int(14.0 / CELL)
	var data := PackedFloat32Array()
	for j in h:
		for i in w:
			data.append_array([1.0, 0.5, 2.0, 0.0, 1.5])
	return {x0 = floori((px - 2.0) / CELL), z0 = floori((pz - 7.0) / CELL), width = w, height = h, data = data}

func _check() -> void:
	var ok := true
	var hc := cpu.get_heights()
	var hg := gpu.get_heights()
	var err := 0.0
	var sig := 0.0
	for i in hc.size():
		err += (hg[i] - hc[i]) * (hg[i] - hc[i])
		sig += hc[i] * hc[i]
	var rel := sqrt(err / sig)
	var same_frame := cpu.get_origin_x() == gpu.origin_x and cpu.get_origin_z() == gpu.origin_z
	print("wake_waves_gpu: GPU vs CPU height RMS error %.3f%% (grids aligned: %s)" % [100.0 * rel, same_frame])
	ok = ok and same_frame and rel < 0.01

	var tc := cpu.get_turbulence()
	var tg := gpu.get_turbulence()
	var terr := 0.0
	var tsig := 0.0
	var behind := 0.0
	var ahead := 0.0
	for j in N:
		for i in N:
			var k := 4 * (j * N + i)
			for c in 4:
				terr += (tg[k + c] - tc[k + c]) * (tg[k + c] - tc[k + c])
				tsig += tc[k + c] * tc[k + c]
			var wz := (gpu.origin_z + j + 0.5) * CELL
			var wx := (gpu.origin_x + i + 0.5) * CELL
			if absf(wx - x) < 3.0:
				if wz > z + 15.0 and wz < z + 25.0: behind = maxf(behind, tg[k])
				if wz < z - 10.0: ahead = maxf(ahead, tg[k])
	var trel := sqrt(terr / tsig)
	print("wake_waves_gpu: turbulence GPU vs CPU RMS error %.4f%%; foam 20 m behind %.3f, ahead %.4f" % [100.0 * trel, behind, ahead])
	ok = ok and trel < 0.01 and behind > 0.05 and ahead < 1e-3

	var lambda := 2.0 * PI * U * U / 9.81
	var kelvin := rad_to_deg(asin(1.0 / 3.0))
	for label in ["cpu", "gpu"]:
		var h := hc if label == "cpu" else hg
		var m := WakeWaveSim.measure_kelvin(h, N, CELL, gpu.origin_x, gpu.origin_z, x, z, Vector2(0, -1), U)
		print("wake_waves_gpu %s: half-angle %.2f deg (Kelvin %.2f), transverse wavelength %.3f m (theory %.3f)" % [
				label, m.half_angle_deg, kelvin, m.transverse_wavelength, lambda])
		if label == "gpu":
			ok = ok and absf(m.half_angle_deg - kelvin) < 1.5 and absf(m.transverse_wavelength - lambda) < 0.03 * lambda
	print("wake_waves_gpu: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("wake_waves_gpu: GPU ship waves wrong")
	gpu.free_resources()
	quit(0 if ok else 1)
