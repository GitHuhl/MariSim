class_name ShipWaves extends Node
## Ship-generated waves and near-field turbulent wake on the rendered water (plan steps 5, 6):
## runs the GPU eWave solver and turbulence channel (WakeWaves) on the physics clock, fed by
## the hull pressure and turbulence sources of tracked SimWorld bodies, on a grid that follows
## a focus ship. water.gdshader adds the waves (height, slope) and merges the turbulence
## (foam, bubbles) into the wake. Ships never feel their own waves: render-side only.
##
##   var waves := ShipWaves.new(); add_child(waves)
##   waves.setup(sim)
##   waves.track(ship_id, true)          # true: the grid follows this ship
##   # every frame, after sim.advance():
##   waves.update()
##
## Each wave step uses the hull's pose at the time update() is called: steps taken in one call
## see the same pose. To give every wave step its own pose, call begin_frame() once a frame and
## update() after every physics step; max_steps_per_frame then limits the whole frame. Without
## begin_frame() it limits each call (fast-forwarding).

const WATER_MAT := preload('res://assets/water/mat_water.tres')

@export var grid_size := 512 ## cells per side
@export var cell := 0.5 ## m; 512 x 0.5 m covers 256 m
@export var step_dt := 1.0 / 60.0 ## s
@export var water_depth := 200.0 ## m
@export var ramp_seconds := 3.0 ## sources fade in, so spawning doesn't ring the grid
@export var max_steps_per_frame := 2 ## beyond this the waves skip ahead instead of catching up (each
## step is ~20 dispatches over the grid: catching up on a slow GPU only makes the next frame slower)
## Scales every hull source. The pressure-patch model puts the full draft at the surface, so
## short waves are probably on the generous side; tune against footage (docs/design/wakes.md).
@export var amplitude := 1.0

var sim : SimWorld
var waves := WakeWaves.new()
var bodies := {} # id -> time first tracked
var focus := -1
var steps_done := 0
var _budget := -1 # wave steps left this frame; -1: begin_frame() not used

func setup(world : SimWorld) -> bool:
	sim = world
	if not waves.setup(grid_size, cell, step_dt, water_depth): return false
	steps_done = int(floor(sim.get_time() / step_dt))
	WATER_MAT.set_shader_parameter(&'ship_waves', waves.texture)
	WATER_MAT.set_shader_parameter(&'ship_turbulence', waves.turbulence_texture)
	return true

func _exit_tree() -> void:
	# Unbind before the GPU texture is freed, or the water material references a dead texture.
	WATER_MAT.set_shader_parameter(&'ship_waves', null)
	WATER_MAT.set_shader_parameter(&'ship_turbulence', null)
	waves.free_resources()

## Coastline/structures/bathymetry for the waves (step 7); see WakeWaves.set_obstacles.
func set_obstacles(field : WakeObstacles, levels := PackedFloat64Array()) -> void:
	waves.set_obstacles(field, levels)

func track(body_id : int, follow := false) -> void:
	bodies[body_id] = sim.get_time()
	if follow or focus < 0: focus = body_id

func begin_frame() -> void:
	_budget = max_steps_per_frame

func update() -> void:
	if sim == null: return
	var target := int(floor(sim.get_time() / step_dt))
	var todo := target - steps_done
	var limit := max_steps_per_frame if _budget < 0 else _budget
	if todo > limit:
		steps_done = target - limit
		todo = limit
	if _budget >= 0: _budget -= todo
	for k in todo:
		_step()
	var origin := sim.get_origin()
	WATER_MAT.set_shader_parameter(&'ship_waves_rect', waves.render_rect(origin[0], origin[2]))

func _step() -> void:
	if focus >= 0:
		# Centre the grid behind the ship, where its wake is.
		var s := sim.get_body_state(focus)
		var com : PackedFloat64Array = s.centre_of_mass
		var v : Vector3 = s.velocity
		var back := Vector2(v.x, v.z).normalized() * (0.25 * grid_size * cell) if Vector2(v.x, v.z).length() > 0.3 else Vector2.ZERO
		waves.recenter(com[0] - back.x, com[2] - back.y)
	var patches := []
	var turbulence := []
	var t := sim.get_time()
	for id in bodies:
		var r := clampf((t - bodies[id]) / ramp_seconds, 0.0, 1.0)
		var sources := sim.get_body_wake_sources(id, cell)
		if sources.is_empty() or r <= 0.0: continue
		turbulence.append(sources.turbulence)
		var patch : Dictionary = sources.pressure
		if patch.is_empty(): continue
		# Per-body ramp: scale this patch's depths (smoothstep).
		if r < 1.0:
			var d : PackedFloat32Array = patch.depth
			var f := r * r * (3.0 - 2.0 * r)
			for i in d.size(): d[i] *= f
			patch.depth = d
		patches.append(patch)
	waves.step(patches, amplitude, turbulence)
	steps_done += 1
