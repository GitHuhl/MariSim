@tool
extends MeshInstance3D
## Handles updating the displacement/normal maps for the water material as well as
## managing wave generation pipelines.

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const SPRAY_MAT := preload('res://assets/water/mat_spray.tres')
const WATER_MESH_HIGH := preload('res://assets/water/clipmap_high.obj')

## LOW: 1 m vertex spacing out to 64 m, then spacing in proportion to distance, about 86 000
## vertices with the horizon. HIGH: 0.25 m near the camera, about 394 000.
enum MeshQuality { LOW, HIGH }
const LOW_HALF := 64 ## m
const LOW_RATIO := 1.0 / 48.0 ## vertex spacing / distance

@export_group('Wave Parameters')
@export_color_no_alpha var water_color : Color = Color(0.1, 0.15, 0.18) :
	set(value): water_color = value; RenderingServer.global_shader_parameter_set(&'water_color', water_color.srgb_to_linear())

@export_color_no_alpha var foam_color : Color = Color(0.73, 0.67, 0.62) :
	set(value): foam_color = value; RenderingServer.global_shader_parameter_set(&'foam_color', foam_color.srgb_to_linear())

## The parameters for wave cascades. Each parameter set represents one cascade.
## Recreates all compute piplines whenever a cascade is added or removed!
@export var parameters : Array[WaveCascadeParameters] :
	set(value):
		var new_size := len(value)
		# All below logic is basically just required for using in the editor!
		for i in range(new_size):
			# Ensure all values in the array have an associated cascade
			if not value[i]: value[i] = WaveCascadeParameters.new()
			if not value[i].is_connected(&'scale_changed', _update_scales_uniform):
				value[i].scale_changed.connect(_update_scales_uniform)
			if not value[i].is_connected(&'wind_changed', _update_wind_uniform):
				value[i].wind_changed.connect(_update_wind_uniform)
			value[i].spectrum_seed = Vector2i(rng.randi_range(-10000, 10000), rng.randi_range(-10000, 10000))
			value[i].time_offset = 120.0 + PI*i # We make sure to choose a time offset such that cascades don't interfere!
			value[i].time = value[i].time_offset
		parameters = value
		_setup_wave_generator()
		_update_scales_uniform()
		_update_wind_uniform()

@export_group('Performance Parameters')
@export_enum('128x128:128', '256x256:256', '512x512:512', '1024x1024:1024') var map_size := 1024 :
	set(value):
		map_size = value
		_setup_wave_generator()
		_update_scales_uniform() # half-texel offset

@export var mesh_quality := MeshQuality.HIGH :
	set(value):
		mesh_quality = value
		mesh = WATER_MESH_HIGH if mesh_quality == MeshQuality.HIGH else _low_mesh()
		_build_horizon()

## Water beyond the detailed mesh, out to this half-size (m). 0 disables it.
@export var horizon_extent := 15000.0 :
	set(value):
		horizon_extent = value
		_build_horizon()

## How many times the wave simulation should update per second.
## With the physics clock (set_wave_time) only cascades without displacement (ripples) keep
## this rate: waves that move the surface are recomputed every frame, in step with the ships.
## Note: This doesn't reduce the frame stutter caused by FFT calculation, only
##       minimizes GPU time taken by it!
@export_range(0, 60) var updates_per_second := 50.0 :
	set(value):
		next_update_time = next_update_time - (1.0/(updates_per_second + 1e-10) - 1.0/(value + 1e-10))
		updates_per_second = value

var wave_generator : WaveGenerator :
	set(value):
		if wave_generator: wave_generator.queue_free()
		wave_generator = value
		add_child(wave_generator)
var rng = RandomNumberGenerator.new()
## Physics-driven wave time (seconds); negative = waves advance with frame time (upstream behaviour).
var wave_time := -1.0
## Floating origin: world (x, z) of render-space zero, as doubles.
var origin_offset := [0.0, 0.0]
var time := 0.0
var next_update_time := 0.0
var _since_update : PackedFloat64Array # per cascade, s of wave time since its last update (physics clock only)
var _drawn_time := -1.0 # wave_time in the last frame
var _spray_time := 0.0 # what the whitecap spray's shaders run on

var displacement_maps := Texture2DArrayRD.new()
var normal_maps := Texture2DArrayRD.new()

func _init() -> void:
	rng.set_seed(1234) # This seed gives big waves!

func _ready() -> void:
	RenderingServer.global_shader_parameter_set(&'water_color', water_color.srgb_to_linear())
	RenderingServer.global_shader_parameter_set(&'foam_color', foam_color.srgb_to_linear())
	_build_horizon()

var _horizon : MeshInstance3D

func _low_mesh() -> PlaneMesh:
	var plane := PlaneMesh.new()
	plane.size = Vector2(2 * LOW_HALF, 2 * LOW_HALF)
	plane.subdivide_width = 2 * LOW_HALF - 1
	plane.subdivide_depth = 2 * LOW_HALF - 1
	return plane

## Rings from the detailed mesh's edge (HIGH: 512 m square, 4 m spacing) to the horizon.
func _build_horizon() -> void:
	if not is_inside_tree(): return
	if _horizon == null:
		_horizon = MeshInstance3D.new()
		_horizon.name = 'Horizon'
		_horizon.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		_horizon.material_override = WATER_MAT
		add_child(_horizon)
	_horizon.visible = horizon_extent > 256.0
	if _horizon.visible:
		if mesh_quality == MeshQuality.HIGH: _horizon.mesh = HorizonMesh.build(256.0, 128, horizon_extent)
		else: _horizon.mesh = HorizonMesh.build(float(LOW_HALF), 2 * LOW_HALF, horizon_extent, LOW_RATIO)

func _process(delta : float) -> void:
	if wave_time >= 0.0:
		# Foam and spray age with the waves, which may be paused or fast-forwarded.
		var waves_moved := maxf(0.0, wave_time - _drawn_time) if _drawn_time >= 0.0 else delta
		_drawn_time = wave_time
		_run_spray(waves_moved, delta)
		_update_driven(delta, waves_moved)
		return
	_run_spray(delta, delta)
	# Update waves once every 1.0/updates_per_second.
	if updates_per_second == 0 or time >= next_update_time:
		var target_update_delta := 1.0 / (updates_per_second + 1e-10)
		var update_delta := delta if updates_per_second == 0 else target_update_delta + (time - next_update_time)
		next_update_time = time + target_update_delta
		_update_water(update_delta)
	time += delta

# Physics clock: this frame shows the sea at wave_time, all displacing cascades together.
func _update_driven(delta : float, waves_moved : float) -> void:
	if wave_generator == null: _setup_wave_generator()
	var ripples_due := updates_per_second == 0 or time >= next_update_time
	if ripples_due and updates_per_second > 0:
		# Next slot on a fixed grid: rounding each update up to a frame would halve the rate at 60 fps.
		next_update_time = maxf(next_update_time + 1.0 / updates_per_second, time - 1.0 / updates_per_second)
	time += delta
	if _since_update.size() != parameters.size():
		_since_update.resize(parameters.size())
		_since_update.fill(0.0)
	var due : PackedInt32Array
	var elapsed : PackedFloat64Array
	for i in parameters.size():
		var params := parameters[i]
		_since_update[i] += waves_moved
		if params.displacement_scale == 0.0 and not ripples_due and not params.should_generate_spectrum: continue
		params.time = params.time_offset + wave_time
		due.append(i)
		elapsed.append(_since_update[i])
		_since_update[i] = 0.0
	wave_generator.update_now(parameters, due, elapsed)

# The whitecap spray: particles emitted and animated on the waves' own clock.
func _run_spray(elapsed : float, delta : float) -> void:
	_spray_time += elapsed
	RenderingServer.global_shader_parameter_set(&'sea_time', _spray_time)
	var emitter := get_node_or_null(^'WaterSprayEmitter') as GPUParticles3D
	if emitter != null and delta > 0.0: emitter.speed_scale = elapsed / delta

func _setup_wave_generator() -> void:
	if parameters.size() <= 0: return
	for param in parameters:
		param.should_generate_spectrum = true

	wave_generator = WaveGenerator.new()
	wave_generator.map_size = map_size
	wave_generator.init_gpu(maxi(2, parameters.size())) # FIXME: This is needed because my RenderContext API sucks...

	displacement_maps.texture_rd_rid = RID()
	normal_maps.texture_rd_rid = RID()
	displacement_maps.texture_rd_rid = wave_generator.descriptors[&'displacement_map'].rid
	normal_maps.texture_rd_rid = wave_generator.descriptors[&'normal_map'].rid

	RenderingServer.global_shader_parameter_set(&'num_cascades', parameters.size())
	RenderingServer.global_shader_parameter_set(&'displacements', displacement_maps)
	RenderingServer.global_shader_parameter_set(&'normals', normal_maps)

## Drive the waves from the physics clock: cascade time = time_offset + t (same as the CPU
## ocean). Call every frame with SimWorld.get_render_time(), the time the ships are drawn at.
func set_wave_time(t : float) -> void:
	wave_time = t

## Floating origin: the world (x, z) that render-space zero corresponds to. Waves stay fixed
## in world space when the origin moves.
func set_origin_offset(x : float, z : float) -> void:
	origin_offset = [x, z]
	_update_scales_uniform()

func _update_scales_uniform() -> void:
	var map_scales : PackedVector4Array; map_scales.resize(len(parameters))
	for i in len(parameters):
		var params := parameters[i]
		var uv_scale := Vector2.ONE / params.tile_length
		map_scales[i] = Vector4(uv_scale.x, uv_scale.y, params.displacement_scale, params.normal_scale)
	# Per-cascade UV offset of the floating origin, wrapped to the tile in double precision so
	# the float uniform stays small however far the origin is. Plus half a texel: texel i is the
	# wave at i / map_size of the tile, so the waves sit in the same place at every map size
	# (and in the CPU ocean, CascadeField::grid_coords).
	var half_texel := 0.5 / map_size
	var map_offsets : PackedVector4Array; map_offsets.resize(len(parameters))
	for i in len(parameters):
		var tile := parameters[i].tile_length
		map_offsets[i] = Vector4(fposmod(origin_offset[0], tile.x) / tile.x + half_texel, fposmod(origin_offset[1], tile.y) / tile.y + half_texel, 0.0, 0.0)
	# No global shader parameter for arrays :(
	WATER_MAT.set_shader_parameter(&'map_scales', map_scales)
	SPRAY_MAT.set_shader_parameter(&'map_scales', map_scales)
	WATER_MAT.set_shader_parameter(&'map_offsets', map_offsets)
	SPRAY_MAT.set_shader_parameter(&'map_offsets', map_offsets)

## Spray off the crests blows with the first cascade's wind, which is the wind the ships feel
## (Weather keeps the two together).
func _update_wind_uniform() -> void:
	if parameters.is_empty(): return
	var angle := deg_to_rad(parameters[0].wind_direction)
	set_spray_wind(Vector2(cos(angle), sin(angle)) * parameters[0].wind_speed)

## The wind of the moment (m/s, along world x and z), to let the spray feel gusts.
func set_spray_wind(wind : Vector2) -> void:
	SPRAY_MAT.set_shader_parameter(&'wind', wind)

func _update_water(delta : float) -> void:
	if wave_generator == null: _setup_wave_generator()
	wave_generator.update(delta, parameters)

func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		displacement_maps.texture_rd_rid = RID()
		normal_maps.texture_rd_rid = RID()
