class_name SkySystem extends Node
## Physical sky (the Prague sky model, Wilkie et al. 2021, via the native PragueSky) with the
## Sun, the Moon and the stars where they are: a UTC clock (date, year, local zone time) and a
## place (latitude, longitude) give the Sun and Moon positions (Meeus; Moon topocentric, both
## refracted), the Moon's phase and distance, and the rotation of the J2000 star catalogue
## (precessed) into the local sky (native sky/astro.h). The sky is baked on a worker thread
## when the Sun or Moon moves SUN_STEP degrees or a setting changes: sunlit sky, moonlit sky
## (the Moon as the light source, its spectrum and brightness from its phase), the night glow.
## Every frame the lights and discs follow the exact positions.
##
## Drives the sky shader (sky map, Sun disc, Moon disc with its phase and earthshine, stars with
## extinction), the Sun and Moon DirectionalLights (colour and intensity from the computed
## irradiance after the atmosphere), the fog colour and the water's sky reflection, on one
## exposure (scene-linear = physical radiance x exposure) with eye adaptation from daylight down
## to starlight. Without the dataset the scene keeps its fixed panorama.
##
##   var sky := SkySystem.new(); add_child(sky)
##   sky.setup(environment, sun_light, mist)  # mist: the FogVolume's FogMaterial (or null)
##   # every frame:
##   sky.update(sim_time)                     # the sky's clock follows the simulation
##
## Dataset: $MARISIM_SKY_DATASET (set by nix-shell), else
## ~/.local/share/marisim/sky/PragueSkyModelGround.dat. Stars: assets/sky/bsc5.txt (Yale Bright
## Star Catalogue, 9096 stars to V 6.5).

const SHADER := preload('res://assets/sky/prague_sky.gdshader')
const DATASET_NAME := "PragueSkyModelGround.dat"
const STAR_CATALOGUE := "res://assets/sky/bsc5.txt"
const STAR_MAP_WIDTH := 4096 ## texels across (x 2048): 0.09 degrees per texel
const STAR_MAP_SCALE := 1e4 ## stored radiance x this (half floats); the shader divides it out
const SUN_STEP := 0.2 ## degrees the Sun or Moon moves before the sky is baked again
const BAKE_WIDTH := 512 ## equirectangular texels across (x 256)

## Exposure: a clear noon sky (sun 60 degrees up, ~100 klux on the ground) renders its zenith at
## ~0.35, roughly the old panorama's brightness. Daylight keeps that exposure (a camera set for
## the day); below ADAPT_BELOW of the reference (low sun, twilight, moonlight, starlight) the view
## is brightened by (threshold / illuminance)^ADAPTATION, up to MAX_ADAPTATION: a full-moon night
## (~0.2 lux) is dim but readable, a moonless one (~1 mlux) dark with bright stars.
const REFERENCE_ILLUMINANCE := 100000.0 / 683.0 ## horizontal, in CIE-Y W/m^2
const REFERENCE_EXPOSURE := 0.055
const ADAPT_BELOW := 0.25
const ADAPTATION := 0.85
const MAX_ADAPTATION := 60000.0
## The scene's volumetric sea mist was tuned against the old sun (light energy 1); the physical
## noon sun is ~2.8, and the mist's forward scattering washed the view out toward the sun. Its
## density is scaled by this while the physical sky is on, which keeps its old look.
const MIST_SCALE := 1.0 / 2.8
## Night vision: below ~30 lux the eye's cones give way to rods and colour fades (mesopic, then
## scotopic vision). The lights keep their physical colour (moonlight ~4300 K); the view's
## saturation falls from the scene's grading at COLOUR_LUX to NIGHT_SATURATION of it at
## NIGHT_LUX and below, so a moonlit sea looks as it does to a person, not tinted.
const COLOUR_LUX := 30.0
const NIGHT_LUX := 0.03
const NIGHT_SATURATION := 0.15
## Earthshine on the Moon's night side relative to its sunlit side, with a full Earth (new Moon).
const EARTHSHINE := 2e-4

signal baked

## Settings: change them through the setters (the clock is rebased so time runs on smoothly).
var enabled := true ## false: the scene's fixed panorama
var time_speed := 1.0 ## sky-clock seconds per simulated second (0: frozen)
var latitude := 50.0 ## degrees, + north
var longitude := -20.0 ## degrees, + east
var visibility := 40.0 ## km, air clarity (20..131.8)
var albedo := 0.1 ## ground/sea albedo for the sky's multiple scattering
var exposure_bias := 0.0 ## EV

var available := false ## dataset loaded
var error := ""
var state := {} ## PragueSky.sky_state() now: sun/moon elevation, azimuth, phase, distance, star_basis
var exposure := REFERENCE_EXPOSURE
var moon_light := DirectionalLight3D.new() ## added next to the Sun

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
var _baked := {}
var _sim_time := 0.0
var _clock_base := 0.0 ## sim time at which the clock was last set
var _base_jd := 0.0 ## UT Julian day at _clock_base
static var _star_texture : ImageTexture # built once, shared by every scene

static func dataset_path() -> String:
	var env := OS.get_environment("MARISIM_SKY_DATASET")
	if not env.is_empty() and FileAccess.file_exists(env): return env
	var data_home := OS.get_environment("XDG_DATA_HOME")
	if data_home.is_empty(): data_home = OS.get_environment("HOME").path_join(".local/share")
	var p := data_home.path_join("marisim/sky").path_join(DATASET_NAME)
	return p if FileAccess.file_exists(p) else ""

func _init() -> void:
	set_datetime(2026, 172, 14.0) # 21 June 2026, 14:00 zone time

func setup(environment : Environment, sun : DirectionalLight3D, mist : FogMaterial = null) -> void:
	_env = environment
	_sun = sun
	_mist = mist
	_original = {
		"mist_density": _mist.density if _mist != null else 0.0,
		"sky_material": _env.sky.sky_material if _env.sky != null else null,
		"sun_transform": _sun.transform, "sun_color": _sun.light_color, "sun_energy": _sun.light_energy,
		"fog_color": _env.fog_light_color, "saturation": _env.adjustment_saturation,
	}
	_material.shader = SHADER
	moon_light.name = "Moon"
	moon_light.visible = false
	moon_light.light_specular = 1.0
	_sun.get_parent().add_child.call_deferred(moon_light)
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
	_material.set_shader_parameter(&'star_map', _stars())
	_material.set_shader_parameter(&'star_map_scale', STAR_MAP_SCALE)
	state = PragueSky.sky_state(jd(), latitude, longitude)
	_apply(_bake(_conditions())) # first frame already right

## Advance the sky's clock with the simulation (call every frame).
func update(sim_time : float) -> void:
	_sim_time = sim_time
	if not available or not enabled: return
	state = PragueSky.sky_state(jd(), latitude, longitude)
	_orient()
	if _task >= 0:
		if not WorkerThreadPool.is_task_completed(_task): return
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
		_apply(_result)
	var c := _conditions()
	if c != _baked_key:
		_task = WorkerThreadPool.add_task(func(): _result = _bake(c), false, "sky bake")

# --- clock -----------------------------------------------------------------------------------
## Nautical time zone (hours from UTC): longitude / 15, rounded.
func utc_offset() -> int:
	return roundi(longitude / 15.0)

## UT Julian day now.
func jd() -> float:
	return _base_jd + (_sim_time - _clock_base) * time_speed / 86400.0

## Local (zone) date and time now: {year, month, day, hour, minute, second, ...} (Time's dict).
func local_datetime() -> Dictionary:
	return Time.get_datetime_dict_from_unix_time(int(floor((jd() - 2440587.5) * 86400.0 + utc_offset() * 3600.0)))

## Local (zone) time of day now (hours).
func current_time() -> float:
	return fposmod((jd() - 2440587.5) * 24.0 + utc_offset(), 24.0)

## Local (zone) day of the year now (1 = 1 January).
func current_day() -> int:
	var d := local_datetime()
	return int(PragueSky.julian_day(d.year, d.month, d.day) - PragueSky.julian_day(d.year, 1, 1)) + 1

func current_year() -> int:
	return local_datetime().year

## "14:05 UTC-1"
func clock_text() -> String:
	var t := current_time()
	var z := utc_offset()
	return "%02d:%02d UTC%s" % [int(t) % 24, int(fmod(t, 1.0) * 60.0), ("+%d" % z) if z > 0 else ("%d" % z if z < 0 else "")]

## Set the local (zone) date and time; the clock runs on from there at time_speed.
func set_datetime(year : int, day_of_year : int, hours : float) -> void:
	_base_jd = PragueSky.julian_day(year, 1, day_of_year + (hours - utc_offset()) / 24.0)
	_clock_base = _sim_time

func set_time_of_day(hours : float) -> void:
	set_datetime(current_year(), current_day(), fposmod(hours, 24.0))

func set_day_of_year(day : int) -> void:
	set_datetime(current_year(), day, current_time())

func set_year(year : int) -> void:
	set_datetime(year, current_day(), current_time())

func set_time_speed(speed : float) -> void:
	_base_jd = jd()
	_clock_base = _sim_time
	time_speed = speed

## Moving east or west keeps the local time (and date): the zone follows the longitude.
func set_longitude(degrees : float) -> void:
	var t := current_time()
	var day := current_day()
	var year := current_year()
	longitude = degrees
	set_datetime(year, day, t)

func set_latitude(degrees : float) -> void:
	latitude = degrees

## The real date and time (the computer's clock, UTC).
func set_now() -> void:
	_base_jd = Time.get_unix_time_from_system() / 86400.0 + 2440587.5
	_clock_base = _sim_time

func set_enabled(on : bool) -> void:
	enabled = on
	if not available: return
	if enabled:
		_baked_key = []
		state = PragueSky.sky_state(jd(), latitude, longitude)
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
	# Quantised so small steps of the clock don't re-bake; settings changes always do.
	var s := state
	return [snappedf(s.sun_elevation, SUN_STEP), snappedf(s.sun_azimuth, SUN_STEP), snappedf(s.moon_elevation, SUN_STEP),
			snappedf(s.moon_azimuth, SUN_STEP), snappedf(s.moon_phase_angle, 1.0), snappedf(s.moon_distance, 1000.0),
			visibility, albedo, exposure_bias, enabled]

func _bake(c : Array) -> Dictionary:
	var moon := {}
	if c[2] > -10.0:
		moon = { "elevation": c[2], "azimuth": c[3], "phase_angle": c[4], "distance": c[5] }
	var b := _sky.bake(c[0], c[1], c[6], c[7], BAKE_WIDTH, moon)
	b.key = c
	b.moon_elevation = c[2]
	b.moon_phase_angle = c[4]
	(b.image as Image).generate_mipmaps() # the water samples it by roughness
	return b

func _apply(b : Dictionary) -> void:
	if b.is_empty() or not enabled: return
	_baked_key = b.key
	_baked = b
	var img : Image = b.image
	if _texture == null or _texture.get_width() != img.get_width():
		_texture = ImageTexture.create_from_image(img)
	else:
		_texture.update(img)

	# Exposure from the light on a horizontal surface: Sun, sky, Moon.
	var sun_irr : Color = b.sun_irradiance
	var moon_irr : Color = b.moon_irradiance
	var sky_irr : Color = b.sky_irradiance
	var illuminance := maxf(1e-12, _y(sun_irr) * maxf(0.0, sin(deg_to_rad(b.sun_elevation))) + _y(sky_irr)
			+ _y(moon_irr) * maxf(0.0, sin(deg_to_rad(b.moon_elevation))))
	var adapt := pow(maxf(1.0, ADAPT_BELOW * REFERENCE_ILLUMINANCE / illuminance), ADAPTATION)
	exposure = REFERENCE_EXPOSURE * minf(MAX_ADAPTATION, adapt) * pow(2.0, exposure_bias)
	var lux := illuminance * 683.0
	var colour := clampf((log(lux) - log(NIGHT_LUX)) / (log(COLOUR_LUX) - log(NIGHT_LUX)), 0.0, 1.0)
	_env.adjustment_saturation = _original.saturation * lerpf(NIGHT_SATURATION, 1.0, colour)

	_material.set_shader_parameter(&'sky_map', _texture)
	_material.set_shader_parameter(&'exposure', exposure)
	var sr : Color = b.sun_radiance
	_material.set_shader_parameter(&'sun_radiance', Vector3(sr.r, sr.g, sr.b))
	var mr : Color = b.moon_radiance
	_material.set_shader_parameter(&'moon_radiance', Vector3(mr.r, mr.g, mr.b))
	_material.set_shader_parameter(&'moon_angular_radius', b.moon_angular_radius)
	var earth := 0.5 * (1.0 - cos(deg_to_rad(b.moon_phase_angle))) # Earth's lit fraction seen from the Moon
	_material.set_shader_parameter(&'moon_earthshine', Vector3(mr.r, mr.g, mr.b) * EARTHSHINE * earth)
	if _env.sky == null: _env.sky = Sky.new()
	_env.sky.sky_material = _material
	if _mist != null: _mist.density = _original.mist_density * MIST_SCALE

	# Lights: Godot's directional light of energy E lights a surface facing it to albedo x E,
	# i.e. E = physical irradiance x exposure / pi (measured; consistent with the sky's ambient).
	_light(_sun, sun_irr, b.sun_elevation > -0.27)
	# Moonlight only when the Sun is down (in daylight it's a millionth of the light).
	_light(moon_light, moon_irr, b.moon_elevation > -0.27 and b.sun_elevation < -0.27)

	var h : Color = b.horizon
	var fog := Color(h.r * exposure, h.g * exposure, h.b * exposure)
	var fm := maxf(fog.r, maxf(fog.g, fog.b))
	if fm > 1.0: fog = fog / fm # fog colour is LDR
	_env.fog_light_color = fog.linear_to_srgb()
	GraphicsQuality.refresh_water_sky(_env)
	_orient()
	baked.emit()

func _light(light : DirectionalLight3D, irr : Color, up : bool) -> void:
	var m := maxf(irr.r, maxf(irr.g, irr.b))
	light.visible = up and m > 0.0
	if light.visible:
		light.light_color = Color(irr.r / m, irr.g / m, irr.b / m).linear_to_srgb()
		light.light_energy = m * exposure / PI

# Exact positions every frame: discs, lights (smooth shadows), stars.
func _orient() -> void:
	if state.is_empty(): return
	var to_sun := _direction(state.sun_elevation, state.sun_azimuth)
	var to_moon := _direction(state.moon_elevation, state.moon_azimuth)
	_material.set_shader_parameter(&'sun_direction', to_sun)
	_material.set_shader_parameter(&'moon_direction', to_moon)
	_material.set_shader_parameter(&'world_to_j2000', (state.star_basis as Basis).transposed())
	_point(_sun, to_sun)
	_point(moon_light, to_moon)

static func _direction(elevation_deg : float, azimuth_deg : float) -> Vector3:
	var e := deg_to_rad(elevation_deg)
	var a := deg_to_rad(azimuth_deg)
	return Vector3(sin(a) * cos(e), sin(e), -cos(a) * cos(e)) # x east, y up, z south

static func _point(light : DirectionalLight3D, toward : Vector3) -> void:
	if not light.is_inside_tree(): return
	var up := Vector3.UP if absf(toward.y) < 0.99 else Vector3.FORWARD
	light.global_transform = Transform3D(Basis.looking_at(-toward, up), light.global_position)

func _restore() -> void:
	if _env.sky != null: _env.sky.sky_material = _original.sky_material
	_sun.visible = true
	_sun.transform = _original.sun_transform
	_sun.light_color = _original.sun_color
	_sun.light_energy = _original.sun_energy
	moon_light.visible = false
	_env.fog_light_color = _original.fog_color
	_env.adjustment_saturation = _original.saturation
	if _mist != null: _mist.density = _original.mist_density
	GraphicsQuality.refresh_water_sky(_env)

static func _stars() -> ImageTexture:
	if _star_texture != null: return _star_texture
	var data := PackedFloat32Array()
	var f := FileAccess.open(STAR_CATALOGUE, FileAccess.READ)
	if f == null:
		push_warning("SkySystem: no star catalogue at " + STAR_CATALOGUE)
		return null
	while not f.eof_reached():
		var line := f.get_line()
		if line.is_empty() or line.begins_with("#"): continue
		var p := line.split(",")
		if p.size() < 4: continue
		data.append_array([p[0].to_float(), p[1].to_float(), p[2].to_float(), p[3].to_float()])
	var img := PragueSky.build_star_map(data, STAR_MAP_WIDTH, STAR_MAP_SCALE)
	img.convert(Image.FORMAT_RGBH) # half the memory; star radiances fit
	_star_texture = ImageTexture.create_from_image(img)
	return _star_texture

static func _y(c : Color) -> float:
	return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b
