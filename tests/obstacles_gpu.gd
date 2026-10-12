extends SceneTree
## Ship waves with obstacles (step 7) on the GPU (WakeWaves) against the CPU reference
## (WakeWaveSim): a hull sails at 3 m/s up a 50 m channel between a quay wall (+x side) and a
## sloping beach (-x side), past a rubble breakwater. Both solvers must agree (heights and
## turbulence), the quay must reflect the wake while the beach absorbs it into breaking foam,
## and nothing may move inside solids. Needs Vulkan:
##   godot4 --path . --rendering-driver vulkan -s res://tests/obstacles_gpu.gd

const N := 256
const CELL := 0.4 # 102 m grid
const DT := 0.04
const U := 3.0
const SECONDS := 30.0
const STEPS_PER_FRAME := 20
const QUAY_X := 25.0
const BEACH_X := -25.0

var obstacles := WakeObstacles.new()
var cpu := WakeWaveSim.new()
var gpu := WakeWaves.new()
var x := 0.0
var z := 0.0
var steps_done := 0
var done := false

func _initialize() -> void:
	if RenderingServer.get_rendering_device() == null:
		push_error("obstacles_gpu: needs a RenderingDevice (vulkan, not --headless)")
		quit(1)
		return
	obstacles.setup(-80.0, -160.0, 0.5, 320, 400, 20.0)
	obstacles.add_polygon(PackedFloat64Array([QUAY_X, -200, 200, -200, 200, 200, QUAY_X, 200]), WakeObstacles.QUAY, 2.0)
	obstacles.add_polygon(PackedFloat64Array([-200, -200, BEACH_X, -200, BEACH_X, 200, -200, 200]), WakeObstacles.BEACH, 1.0)
	obstacles.add_polygon(PackedFloat64Array([8, -60, QUAY_X, -60, QUAY_X, -52, 8, -52]), WakeObstacles.RUBBLE, 2.0)
	obstacles.finalize()
	obstacles.slope_shore(WakeObstacles.BEACH, 15.0, 6.0)
	cpu.setup(N, CELL, DT, 20.0)
	gpu.setup(N, CELL, DT, 20.0)
	var levels := PackedFloat64Array([0.5, 2.0, 6.0, 20.0])
	cpu.set_depth_levels(levels)
	cpu.set_obstacles(obstacles)
	gpu.set_obstacles(obstacles, levels)

func _process(_delta : float) -> bool:
	var total := int(SECONDS / DT)
	for k in STEPS_PER_FRAME:
		if steps_done >= total: break
		z -= U * DT
		var r := minf(1.0, steps_done * DT / 2.0)
		var ramp := r * r * (3.0 - 2.0 * r)
		cpu.recenter(x, z + 0.2 * N * CELL)
		gpu.recenter(x, z + 0.2 * N * CELL)
		var patch := WakeWaveSim.make_hull_patch(x, z, 12.0, 3.0, 1.5, CELL) # deep: its waves break on the beach
		cpu.step([patch], ramp, [])
		gpu.step([patch], ramp, [])
		steps_done += 1
	if steps_done < total or done: return false
	done = true
	_check()
	return false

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
	var tc := cpu.get_turbulence()
	var tg := gpu.get_turbulence()
	var terr := 0.0
	var tsig := 0.0
	for i in tc.size():
		terr += (tg[i] - tc[i]) * (tg[i] - tc[i])
		tsig += tc[i] * tc[i]
	var trel := sqrt(terr / maxf(tsig, 1e-30))
	var aligned := cpu.get_origin_x() == gpu.origin_x and cpu.get_origin_z() == gpu.origin_z
	print("obstacles_gpu: GPU vs CPU height RMS error %.4f%%, turbulence %.4f%% (grids aligned: %s)" % [100.0 * rel, 100.0 * trel, aligned])
	ok = ok and aligned and rel < 0.01 and trel < 0.01

	# Behind the ship (z between 10 and 50 m astern): wave energy in 6 m bands off each shore,
	# foam on the beach, nothing inside solids.
	var quay_e := 0.0
	var beach_e := 0.0
	var beach_foam := 0.0
	var quay_foam := 0.0
	var solid_max := 0.0
	for j in N:
		for i in N:
			var wx := (gpu.origin_x + i + 0.5) * CELL
			var wz := (gpu.origin_z + j + 0.5) * CELL
			var k := j * N + i
			if wz < z + 10.0 or wz > z + 50.0: continue
			if wx > QUAY_X - 6.0 and wx < QUAY_X: quay_e += hg[k] * hg[k]
			if wx < BEACH_X + 6.0 and wx > BEACH_X: beach_e += hg[k] * hg[k]
			if wx < BEACH_X + 30.0 and wx > BEACH_X: beach_foam = maxf(beach_foam, tg[4 * k]) # the beach's sponge band
			if wx > QUAY_X - 10.0 and wx < QUAY_X: quay_foam = maxf(quay_foam, tg[4 * k])
			if wx > QUAY_X + 1.0 or wx < BEACH_X - 1.0: solid_max = maxf(solid_max, absf(hg[k]))
	print("obstacles_gpu: wave energy off the quay %s vs off the beach %s (m2); foam on the beach %.4f vs at the quay %.4f; max |h| in solids %s" % [str(quay_e), str(beach_e), beach_foam, quay_foam, str(solid_max)])
	ok = ok and quay_e > 5.0 * beach_e and beach_foam > 0.003 and solid_max == 0.0 # (quay side foam: the rubble breakwater)
	print("obstacles_gpu: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("obstacles_gpu: ship waves with obstacles wrong")
	gpu.free_resources()
	quit(0 if ok else 1)
