class_name SkySystem extends Node
## Physical sky (the Prague sky model, Wilkie et al. 2021, via the native PragueSky): sun
## position from time of day, date and latitude; the sky baked on a worker thread whenever the
## sun moves SUN_STEP degrees or a setting changes; drives the sky shader, the sun light
## (direction, colour, intensity), the fog colour and the water's sky reflection, all on one
## exposure (scene-linear = physical radiance x exposure, with eye adaptation to the light
## level). Without the dataset the scene keeps its fixed panorama.
##
##   var sky := SkySystem.new(); add_child(sky)
##   sky.setup(environment, sun_light, mist)  # mist: the FogVolume's FogMaterial (or null); bakes
##                                           # once, synchronously, if the dataset is found
##   # every frame:
##   sky.update(sim_time)                  # seconds of simulation; the sky's clock follows it
##
## Dataset: $MARISIM_SKY_DATASET (set by nix-shell), else
## ~/.local/share/marisim/sky/PragueSkyModelGround.dat.

const SHADER := preload('res://assets/sky/prague_sky.gdshader')
const DATASET_NAME := "PragueSkyModelGround.dat"
const SUN_STEP := 0.2 ## degrees the sun moves before the sky is baked again
const BAKE_WIDTH := 512 ## equirectangular texels across (x 256)

## Exposure: a clear noon sky (sun 60 degrees up, ~100 klux on the ground) renders its zenith at
## ~0.35, roughly the old panorama's brightness. Daylight keeps that exposure (a camera set for
## the day: an afternoon sun lights the deck as brightly as at noon); below ADAPT_BELOW of the
## reference (low sun, twilight, night) the view is brightened by (threshold / illuminance)^
## ADAPTATION, up to MAX_ADAPTATION (eyes adapt, but dusk is dusk).
const REFERENCE_ILLUMINANCE := 100000.0 / 683.0 ## horizontal, in CIE-Y W/m^2
const REFERENCE_EXPOSURE := 0.055
const ADAPT_BELOW := 0.25
const ADAPTATION := 0.75
const MAX_ADAPTATION := 300.0
## The scene's volumetric sea mist was tuned against the old sun (light energy 1); the physical
## noon sun is ~2.8, and the mist's forward scattering washed the view out toward the sun. Its
## density is scaled by this while the physical sky is on, which keeps its old look.
const MIST_SCALE := 1.0 / 2.8

signal baked

## Settings (change freely; the next bake picks them up).
var enabled := true ## false: the scene's fixed panorama
var time_of_day := 14.0 ## local solar time, hours
var time_speed := 1.0 ## sky-clock seconds per simulated second (0: frozen)
var day_of_year := 172.0 ## 1 = 1 January
var latitude := 50.0 ## degrees, + north
var visibility := 40.0 ## km, air clarity (20..131.8)
var albedo := 0.1 ## ground/sea albedo for the sky's multiple scattering
var exposure_bias := 0.0 ## EV

var available := false ## dataset loaded
var error := ""
var sun_elevation := 0.0 ## degrees, as last baked
var sun_azimuth := 0.0 ## degrees (compass)
var exposure := REFERENCE_EXPOSURE

var _sky := PragueSky.new()
var _env : Environment
var _sun : DirectionalLight3D
var _mist : FogMaterial
var _material := ShaderMaterial.new()
var _texture : ImageTexture
var _original := {}
var _task := -1
var _result := {}
var _baked_key := []
var _sim_time := 0.0
var _clock_base := 0.0 ## sim time at which time_of_day was last set

static func dataset_path() -> String:
	var env := OS.get_environment("MARISIM_SKY_DATASET")
	if not env.is_empty() and FileAccess.file_exists(env): return env
	var data_home := OS.get_environment("XDG_DATA_HOME")
	if data_home.is_empty(): data_home = OS.get_environment("HOME").path_join(".local/share")
	var p := data_home.path_join("marisim/sky").path_join(DATASET_NAME)
	return p if FileAccess.file_exists(p) else ""

func setup(environment : Environment, sun : DirectionalLight3D, mist : FogMaterial = null) -> void:
	_env = environment
	_sun = sun
	_mist = mist
	_original = {
		"mist_density": _mist.density if _mist != null else 0.0,
		"sky_material": _env.sky.sky_material if _env.sky != null else null,
		"sun_transform": _sun.transform, "sun_color": _sun.light_color, "sun_energy": _sun.light_energy,
		"fog_color": _env.fog_light_color,
	}
	_material.shader = SHADER
	var path := dataset_path()
	if path.is_empty():
		error = "sky dataset not found (enter nix-shell, or put %s in ~/.local/share/marisim/sky/)" % DATASET_NAME
		push_warning("SkySystem: " + error + "; keeping the fixed panorama")
		return
	available = _sky.load(path)
	if not available:
		error = _sky.get_error()
		push_warning("SkySystem: " + error)
		return
	_apply(_bake(_conditions())) # first frame already right

## Advance the sky's clock with the simulation (call every frame).
func update(sim_time : float) -> void:
	_sim_time = sim_time
	if not available: return
	if _task >= 0:
		if not WorkerThreadPool.is_task_completed(_task): return
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
		_apply(_result)
	var c := _conditions()
	if c != _baked_key:
		_task = WorkerThreadPool.add_task(func(): _result = _bake(c), false, "sky bake")

## Set the time of day (hours); the clock runs on from here at time_speed.
func set_time_of_day(hours : float) -> void:
	time_of_day = fposmod(hours, 24.0)
	_clock_base = _sim_time

func set_time_speed(speed : float) -> void:
	time_of_day = current_time()
	_clock_base = _sim_time
	time_speed = speed

## Local solar time now (hours).
func current_time() -> float:
	return fposmod(time_of_day + (_sim_time - _clock_base) * time_speed / 3600.0, 24.0)

func set_enabled(on : bool) -> void:
	enabled = on
	if not available: return
	if enabled:
		_baked_key = [] # re-apply on the next update
		_apply(_bake(_conditions()))
	else:
		_restore()

func _exit_tree() -> void:
	if _task >= 0:
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
	# The environment, sky and mist are shared resources of main.tscn: hand them back as found,
	# or a restarted scene would capture (and scale) the changed values.
	if available and enabled: _restore()

# --- baking ----------------------------------------------------------------------------------
func _conditions() -> Array:
	var sun := PragueSky.sun_position(latitude, day_of_year, current_time())
	# Quantised so small steps of the clock don't re-bake; settings changes always do.
	return [snappedf(sun.x, SUN_STEP), snappedf(sun.y, SUN_STEP), visibility, albedo, exposure_bias, enabled]

func _bake(c : Array) -> Dictionary:
	var b := _sky.bake(c[0], c[1], c[2], c[3], BAKE_WIDTH)
	b.key = c
	(b.image as Image).generate_mipmaps() # the water samples it by roughness
	return b

func _apply(b : Dictionary) -> void:
	if b.is_empty() or not enabled: return
	_baked_key = b.key
	sun_elevation = b.sun_elevation
	sun_azimuth = b.sun_azimuth
	var img : Image = b.image
	if _texture == null or _texture.get_width() != img.get_width():
		_texture = ImageTexture.create_from_image(img)
	else:
		_texture.update(img)

	# Exposure from the light on a horizontal surface (sun + sky).
	var e := deg_to_rad(sun_elevation)
	var sun_irr : Color = b.sun_irradiance
	var sky_irr : Color = b.sky_irradiance
	var illuminance := maxf(1e-9, _y(sun_irr) * maxf(0.0, sin(e)) + _y(sky_irr))
	var adapt := pow(maxf(1.0, ADAPT_BELOW * REFERENCE_ILLUMINANCE / illuminance), ADAPTATION)
	exposure = REFERENCE_EXPOSURE * minf(MAX_ADAPTATION, adapt) * pow(2.0, exposure_bias)

	var a := deg_to_rad(sun_azimuth)
	var to_sun := Vector3(sin(a) * cos(e), sin(e), -cos(a) * cos(e)) # x east, y up, z south
	_material.set_shader_parameter(&'sky_map', _texture)
	_material.set_shader_parameter(&'exposure', exposure)
	_material.set_shader_parameter(&'sun_direction', to_sun)
	var sr : Color = b.sun_radiance
	_material.set_shader_parameter(&'sun_radiance', Vector3(sr.r, sr.g, sr.b))
	if _env.sky == null: _env.sky = Sky.new()
	_env.sky.sky_material = _material
	if _mist != null: _mist.density = _original.mist_density * MIST_SCALE

	# Sun light: Godot's directional light of energy E lights a surface facing it to albedo x E,
	# i.e. E = physical irradiance x exposure / pi (measured; consistent with the sky's ambient).
	var m := maxf(sun_irr.r, maxf(sun_irr.g, sun_irr.b))
	_sun.visible = m > 0.0
	if m > 0.0:
		_sun.light_color = Color(sun_irr.r / m, sun_irr.g / m, sun_irr.b / m).linear_to_srgb()
		_sun.light_energy = m * exposure / PI
		var up := Vector3.UP if absf(to_sun.y) < 0.99 else Vector3.FORWARD
		_sun.global_transform = Transform3D(Basis.looking_at(-to_sun, up), _sun.global_position)

	var h : Color = b.horizon
	var fog := Color(h.r * exposure, h.g * exposure, h.b * exposure)
	var fm := maxf(fog.r, maxf(fog.g, fog.b))
	if fm > 1.0: fog = fog / fm # fog colour is LDR
	_env.fog_light_color = fog.linear_to_srgb()
	GraphicsQuality.refresh_water_sky(_env)
	baked.emit()

func _restore() -> void:
	if _env.sky != null: _env.sky.sky_material = _original.sky_material
	_sun.visible = true
	_sun.transform = _original.sun_transform
	_sun.light_color = _original.sun_color
	_sun.light_energy = _original.sun_energy
	_env.fog_light_color = _original.fog_color
	if _mist != null: _mist.density = _original.mist_density
	GraphicsQuality.refresh_water_sky(_env)

static func _y(c : Color) -> float:
	return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b
