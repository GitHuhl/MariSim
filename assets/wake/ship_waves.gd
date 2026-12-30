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
## update() takes one wave step, however long the frame was: a step is ~20 passes over the grid
## (~40 near a coast), and a slow graphics card that had to catch up with several would only
## make the next frame slower. The solver is exact for any step length; what a longer step loses
## is the hull's poses in between. When fast-forwarding, call keep_up() after every physics step.

const WATER_MAT := preload('res://assets/water/mat_water.tres')

@export var grid_size := 512 ## cells per side
@export var cell := 0.5 ## m; 512 x 0.5 m covers 256 m
@export var step_dt := 1.0 / 60.0 ## s; a step is a whole number of these
@export var water_depth := 200.0 ## m
@export var ramp_seconds := 3.0 ## sources fade in, so spawning doesn't ring the grid
@export var longest_step := 6 ## step_dts in one step at most; beyond that the waves skip time
## Scales every hull source. The pressure-patch model puts the full draft at the surface, so
## short waves are probably on the generous side; tune against footage (docs/design/wakes.md).
@export var amplitude := 1.0

var sim : SimWorld
var waves := WakeWaves.new()
var bodies := {} # id -> time first tracked
var focus := -1
var steps_done := 0 # step_dts since the sim's time 0
var time_run := 0.0 # s the waves themselves have run
var _obstacles : WakeObstacles
var _levels := PackedFloat64Array()

func setup(world : SimWorld) -> bool:
	sim = world
	if not waves.setup(grid_size, cell, step_dt, water_depth): return false
	steps_done = int(floor(sim.get_time() / step_dt))
	WATER_MAT.set_shader_parameter(&'ship_waves', waves.texture)
	WATER_MAT.set_shader_parameter(&'ship_turbulence', waves.turbulence_texture)
	return true

## Another grid while running, e.g. for another graphics preset. The waves start from calm.
func set_grid(size : int, cell_size : float) -> void:
	if size == grid_size and is_equal_approx(cell_size, cell): return
	grid_size = size
	cell = cell_size
	if sim == null: return # setup() will use it
	_unbind()
	if setup(sim) and _obstacles != null: waves.set_obstacles(_obstacles, _levels)

func _exit_tree() -> void:
	_unbind()

func _unbind() -> void:
	# Unbind before the GPU texture is freed, or the water material references a dead texture.
	WATER_MAT.set_shader_parameter(&'ship_waves', null)
	WATER_MAT.set_shader_parameter(&'ship_turbulence', null)
	waves.free_resources()

## Coastline/structures/bathymetry for the waves (step 7); see WakeWaves.set_obstacles.
func set_obstacles(field : WakeObstacles, levels := PackedFloat64Array()) -> void:
	_obstacles = field
	_levels = levels
	waves.set_obstacles(field, levels)

func track(body_id : int, follow := false) -> void:
	bodies[body_id] = sim.get_time()
	if follow or focus < 0: focus = body_id

func update() -> void:
	if sim == null: return
	var target := int(floor(sim.get_time() / step_dt))
	var due := target - steps_done
	if due > 0: _step(mini(due, longest_step) * step_dt)
	steps_done = target
	var origin := sim.get_origin()
	WATER_MAT.set_shader_parameter(&'ship_waves_rect', waves.render_rect(origin[0], origin[2]))

## Take a wave step if `longest_step` is due already, before the frame's physics is finished.
func keep_up() -> void:
	if sim == null or int(floor(sim.get_time() / step_dt)) - steps_done < longest_step: return
	_step(longest_step * step_dt)
	steps_done += longest_step

func _step(dt : float) -> void:
	waves.dt = dt
	time_run += dt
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
