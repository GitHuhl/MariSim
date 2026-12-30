class_name Weather extends RefCounted
## Sea state and visibility for a scene: wind speed and direction, wave height, swell and
## visibility, applied to the rendered ocean (Water's cascades), the physics ocean (SimWorld
## cascades rebuilt at the current physics time, so the ship feels what you see) and the fog.
##
## The scene's cascades (main.tscn) are the reference: wind REF_WIND m/s from their own
## direction. Each cascade's wind scales with wind_speed / REF_WIND (at least 2 m/s), its
## displacement with wave_scale, its normals with ripple_scale, its swell with swell.
##
##   var weather := Weather.new()
##   weather.capture(water)                       # once, before changing anything
##   weather.set_preset(0)                        # or set fields
##   weather.apply(water, sim, environment)       # render + physics + fog
##   weather.restore()                            # when the scene ends

const REF_WIND := 10.0 ## m/s, the reference cascades' wind (main.tscn's first cascade)
const MIN_WIND := 2.0 ## m/s, per cascade

## Beaufort steps, each aiming at a typical significant wave height (Hs, open sea; ±30 % from
## place to place): wave scales were measured on main.tscn's cascades (4 sigma of the physics sea; the cascades alone give
## Hs ~3-9 m whatever the wind, since their tiles (16-88 m) cap the wavelength, so height is
## set mostly by the wave scale). Heavy weather is steep, short sea: the tiles can't hold the
## long waves of a real gale. "Calm (harbour)" is the slice's sheltered water.
const PRESETS := [
	{ "name": "Calm (harbour)", "wind": 3.5, "wave": 0.2, "ripple": 0.6, "swell": 1.0 }, # Hs ~0.6 m
	{ "name": "Light breeze (Bft 3)", "wind": 5.0, "wave": 0.18, "ripple": 0.6, "swell": 1.0 }, # Hs ~0.6 m
	{ "name": "Moderate breeze (Bft 4-5)", "wind": 10.0, "wave": 0.3, "ripple": 0.75, "swell": 1.0 }, # Hs ~2 m
	{ "name": "Strong breeze (Bft 6)", "wind": 12.5, "wave": 0.36, "ripple": 0.8, "swell": 1.1 }, # Hs ~3 m
	{ "name": "Near gale (Bft 7)", "wind": 15.5, "wave": 0.45, "ripple": 0.9, "swell": 1.2 }, # Hs ~4.5 m
	{ "name": "Gale (Bft 8)", "wind": 19.0, "wave": 0.6, "ripple": 1.0, "swell": 1.4 }, # Hs ~6 m
	{ "name": "Storm (Bft 9-10, scene maximum)", "wind": 24.0, "wave": 0.9, "ripple": 1.0, "swell": 1.6 }, # Hs ~8-9 m
]
const MODERATE := 2

var wind_speed := REF_WIND ## m/s
var wind_from := 0.0 ## compass degrees the wind blows from (set by capture())
var gusts := 1.0 ## how much the wind varies about that: 1 as measured at sea, 0 steady
var wave_scale := 1.0 ## wave height (displacement) multiplier
var ripple_scale := 1.0 ## short-wave normal multiplier
var swell := 1.0 ## multiplier on the cascades' swell (elongated, parallel crests)
var visibility := 12000.0 ## m: fog reaches full density here

var _base := [] # per cascade: wind, direction, displacement, normal, swell
var _base_from := 0.0
var _fog_begin := 1500.0
var _fog_end := 12000.0
var _cascades : Array[WaveCascadeParameters] = [] # the captured resources, for restore()
var _env : Environment

## Remember the scene's cascades and fog as the reference. Call once, before any change.
func capture(water : Node, env : Environment = null) -> void:
	_base.clear()
	_cascades.clear()
	for p : WaveCascadeParameters in water.parameters:
		_cascades.append(p)
		_base.append({ "wind": p.wind_speed, "dir": p.wind_direction, "disp": p.displacement_scale,
				"normal": p.normal_scale, "swell": p.swell, "whitecap": p.whitecap })
	_base_from = from_direction(_base[0].dir) if not _base.is_empty() else 0.0
	wind_from = _base_from
	_env = env
	if env != null:
		visibility = env.fog_depth_end
		_fog_end = env.fog_depth_end
		_fog_begin = env.fog_depth_begin

## Hand the cascades and the fog back as captured. They are shared resources of main.tscn, which
## stay loaded when a scene restarts: left scaled, the next capture() would take them as the
## reference and scale them again, flattening the sea a little more on every restart.
func restore() -> void:
	for i in _cascades.size():
		var p := _cascades[i]
		var b : Dictionary = _base[i]
		p.wind_speed = b.wind
		p.wind_direction = b.dir
		p.displacement_scale = b.disp
		p.normal_scale = b.normal
		p.swell = b.swell
		p.whitecap = b.whitecap
	if _env != null:
		_env.fog_depth_end = _fog_end
		_env.fog_depth_begin = _fog_begin

func set_preset(index : int) -> void:
	var p : Dictionary = PRESETS[clampi(index, 0, PRESETS.size() - 1)]
	wind_speed = p.wind
	wave_scale = p.wave
	ripple_scale = p.ripple
	swell = p.swell

## Index of the preset these settings match, or -1 (custom).
func preset_index() -> int:
	for i in PRESETS.size():
		var p : Dictionary = PRESETS[i]
		if is_equal_approx(wind_speed, p.wind) and is_equal_approx(wave_scale, p.wave) \
				and is_equal_approx(ripple_scale, p.ripple) and is_equal_approx(swell, p.swell):
			return i
	return -1

## sim may be null (render only). env may be null (no fog change).
func apply(water : Node, sim : SimWorld, env : Environment = null) -> void:
	var turn := wind_from - _base_from
	for i in mini(_base.size(), water.parameters.size()):
		var p : WaveCascadeParameters = water.parameters[i]
		var b : Dictionary = _base[i]
		p.wind_speed = maxf(MIN_WIND, b.wind * (wind_speed / REF_WIND))
		p.wind_direction = b.dir if is_zero_approx(turn) else wrapf(b.dir + turn, -180.0, 180.0) # compass bearing = 270 + direction
		p.displacement_scale = b.disp * wave_scale
		p.normal_scale = b.normal * ripple_scale
		p.swell = clampf(b.swell * swell, 0.0, 2.0)
		# Whitecaps: the spectrum pipeline makes foam where the surface Jacobian J of the
		# *unscaled* waves drops below `whitecap`. Scaled by wave_scale, J - 1 scales too, so the
		# same breaking criterion would be J < 1 - (1 - whitecap) / wave_scale; that leaves a
		# Bft 4-5 sea with no whitecaps at all (real whitecapping follows the wind more than the
		# height), so the square root of the scale is used: tuned by eye.
		p.whitecap = b.whitecap if is_equal_approx(wave_scale, 1.0) else 1.0 - (1.0 - b.whitecap) / sqrt(maxf(wave_scale, 0.0001))
	if sim != null:
		sim.clear_ocean_cascades()
		for p in water.parameters:
			sim.add_ocean_cascade(p, water.map_size)
	if sim != null:
		# What the ships feel: the wind on their windage, and the mean drift of the sea
		# (waves run downwind), from the significant wave height just built.
		sim.set_wind(wind_speed, wind_from)
		sim.set_gusts(gusts)
		var o := sim.get_origin()
		sim.set_wave_drift(measure_hs(sim, o[0], o[2]), fposmod(wind_from + 180.0, 360.0))
	if env != null:
		env.fog_depth_end = visibility
		env.fog_depth_begin = minf(_fog_begin, 0.125 * visibility)

## Significant wave height (m) of the physics sea around world (x, z): 4 standard deviations of
## the surface over a 300 m square at the current physics time.
static func measure_hs(sim : SimWorld, x : float, z : float) -> float:
	var s1 := 0.0
	var s2 := 0.0
	var n := 0
	for i in 30:
		for j in 30:
			var h := sim.get_ocean_height(x + 10.3 * i - 150.0, z + 10.7 * j - 150.0)
			s1 += h
			s2 += h * h
			n += 1
	return 4.0 * sqrt(maxf(0.0, s2 / n - (s1 / n) * (s1 / n)))

## Compass bearing the wind comes from, for a cascade wind_direction (degrees, the angle in
## the x (east) / z (south) plane the waves travel along).
static func from_direction(direction_deg : float) -> float:
	var a := deg_to_rad(direction_deg)
	var to := rad_to_deg(atan2(cos(a), -sin(a))) # compass bearing of (x, z) = (cos a, sin a)
	return fposmod(to + 180.0, 360.0)
