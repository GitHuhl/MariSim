class_name ShipScene extends Node3D
## Shared by the playable ship scenes (harbour_slice, open_ocean): one ship from a vessel pack
## on the ocean of main.tscn, its waves, wake and spray, the views (ShipCameras), the HUD
## with its wheel and levers, the settings panel (F1: lighting, anti-aliasing, weather) and the
## ship's keys, on a fixed physics step.
##
## The ship's orders live in the simulation (SimWorld.set_body_unit() and friends): the keys,
## the HUD's controls and an autopilot all write there, and the HUD shows what's there. Giving
## an order by hand while an autopilot drives takes over from it (_take_over()).
##
## Keys: W/S engine order (twin screws: Shift+W/S port, Ctrl+W/S starboard), A/D helm (pod
## ships: the pods), Z/C bow thruster to port/starboard, X thrusters stop, Space stop all
## + midships; views 1 orbit (right mouse button
## held to orbit), 2 helm, 3 on foot; Tab HUD, G lighting preset, F1 settings.
##
## A subclass builds the world in _ready() between _begin_world() and _begin_ship(), and may
## override _controls(dt) (called every physics step), _sync() (every frame), _pilot_text(),
## _take_over(), _ship_key(event).

@export var ship_waves_enabled := true ## the eWave grid (heavy on software rendering)
## Simulated seconds per real second, for the ships, sea and sky alike (0: paused). Above 1 it is
## held to what this computer manages smoothly, unless `limit_speed` is off (tests).
@export var time_scale := 1.0:
	set(value): sim.speed = value
	get: return sim.speed
@export var limit_speed := true:
	set(value): sim.speed_limited = value
	get: return sim.speed_limited

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var weather := Weather.new()
var sky := SkySystem.new()
var pack : VesselPack
var ship_id := -1
var ship : Node3D
var moving_parts : MovingParts
var ship_waves := ShipWaves.new()
var wake := WakeRenderer.new()
var far := FarWaveRenderer.new()
var spray := SprayRenderer.new()
var smoke := SmokeRenderer.new()
var cams := ShipCameras.new()
var hud := ShipHud.new()
var settings := SettingsPanel.new()
var graphics := GraphicsQuality.Level.LOW
var aa := GraphicsQuality.AA.AUTO
var render_scale := 0.0 ## 3D resolution (GraphicsQuality.SCALES); 0: the lighting level's
var max_rudder_deg := 35.0

## Floating origin at `origin` (world x, y, z); the reference sea state is main.tscn's.
func _begin_world(origin : Array) -> void:
	main.should_render_imgui = false
	sim.set_origin(origin[0], origin[1], origin[2])
	water.set_origin_offset(origin[0], origin[2])
	weather.capture(water, _environment())
	add_child(sky)
	var mist := main.get_node_or_null("FogVolume") as FogVolume
	sky.setup(_environment(), main.get_node("Sun"), mist.material as FogMaterial if mist != null else null)

func _exit_tree() -> void:
	weather.restore()

## Rebuild the rendered and the physics ocean (and fog) from `weather`.
func apply_weather() -> void:
	weather.apply(water, sim, _environment())
	if settings.weather != null:
		var origin := sim.get_origin()
		var at : PackedFloat64Array = sim.get_body_state(ship_id).centre_of_mass if ship_id >= 0 else origin
		settings.show_wave_height(Weather.measure_hs(sim, at[0], at[2]))

## After the ship is spawned (ship_id, ship, pack set): views, HUD, effects, settings.
## obstacles: the wave grid's coastline (null: open water).
func _begin_ship(obstacles : WakeObstacles = null, vessel_paths := PackedStringArray(), vessel_names := PackedStringArray(), current_vessel := "") -> void:
	moving_parts = MovingParts.new(pack, ship)
	max_rudder_deg = pack.propulsion_settings().get("max_rudder_deg", 35.0)
	add_child(hud)
	hud.setup(sim.get_body_units(ship_id), max_rudder_deg, _has_autopilot(), pack.has_rudder())
	hud.helm_ordered.connect(func(helm):
		_take_over()
		sim.set_body_helm(ship_id, helm))
	hud.unit_ordered.connect(func(unit, order):
		_take_over()
		sim.set_body_unit(ship_id, unit, order))
	hud.stop_ordered.connect(_stop_all)
	hud.pilot_pressed.connect(_toggle_autopilot)
	var saved := SettingsPanel.load_lighting()
	graphics = (saved if saved >= 0 else GraphicsQuality.auto_level()) as GraphicsQuality.Level
	aa = SettingsPanel.load_aa()
	render_scale = SettingsPanel.load_scale()
	apply_graphics()
	GraphicsQuality.exclude_from_gi(water) # follows the camera, displaced in the shader
	GraphicsQuality.dynamic_gi(ship)
	# The ship views drive the camera; the scene's free-fly camera script stays out of it.
	var cam := get_viewport().get_camera_3d()
	cam.set_process(false)
	cam.set_process_input(false)
	add_child(cams)
	cams.setup(cam, ship, pack)
	add_child(ship_waves)
	if ship_waves_enabled and ship_waves.setup(sim):
		if obstacles != null: ship_waves.set_obstacles(obstacles)
		ship_waves.track(ship_id, true)
	add_child(wake)
	wake.track(sim, ship_id)
	add_child(far)
	# Each redraws a 2048 x 2048 map: take turns.
	wake.redraw_every = 2
	far.redraw_every = 2
	far.redraw_phase = 1
	add_child(spray)
	add_child(smoke)
	for n in [wake, far, spray, smoke]: GraphicsQuality.exclude_from_gi(n)
	add_child(settings)
	settings.setup(weather, sky, graphics, aa, vessel_paths, vessel_names, current_vessel, time_scale)
	var com : PackedFloat64Array = sim.get_body_state(ship_id).centre_of_mass
	settings.show_wave_height(Weather.measure_hs(sim, com[0], com[2]))
	settings.lighting_changed.connect(func(level):
		graphics = level
		apply_graphics())
	settings.aa_changed.connect(func(a):
		aa = a
		GraphicsQuality.apply_aa(get_viewport(), graphics, aa))
	settings.scale_changed.connect(func(s):
		render_scale = s
		GraphicsQuality.apply_scale(get_viewport(), graphics, render_scale))
	settings.weather_changed.connect(apply_weather)
	settings.vessel_chosen.connect(_vessel_chosen)
	settings.speed_changed.connect(func(speed): time_scale = speed)

## Put `graphics`, `aa` and `render_scale` into effect.
func apply_graphics() -> void:
	GraphicsQuality.apply(_environment(), get_viewport(), graphics, aa)
	GraphicsQuality.apply_scale(get_viewport(), graphics, render_scale)
	GraphicsQuality.apply_water(water, graphics)
	GraphicsQuality.apply_ship_waves(ship_waves, graphics)
	GraphicsQuality.apply_shadows(main.get_node("Sun"), graphics)
	GraphicsQuality.apply_shadows(sky.moon_light, graphics)

func _environment() -> Environment:
	return main.get_node("Environment").environment

# --- simulation loop -------------------------------------------------------------------------
func _process(delta : float) -> void:
	if ship_id < 0: return
	# One clock for everything. It falls behind real time when frames are slow, instead of piling
	# up steps (each catch-up frame would be slower still: a death spiral). See physics/pacer.h.
	var fast_forward := ship_waves_enabled and time_scale > 1.0
	sim.run_frame(delta, _controls, _after_fast_step if fast_forward else Callable())
	if ship_waves_enabled: ship_waves.update()
	sync_visuals()

# Fast-forward runs more physics per frame than one ship-wave step may cover.
func _after_fast_step(_dt : float) -> void:
	ship_waves.keep_up()

## Every physics step, before it: an autopilot gives its orders here.
func _controls(_dt : float) -> void:
	pass

## Everything drawn shows one moment, sim.get_render_time(): the sim's transforms, spray and
## wakes are already given at it.
func sync_visuals() -> void:
	var t := sim.get_render_time()
	water.set_wave_time(t)
	sky.update(t)
	ship.transform = sim.get_body_transform(ship_id)
	moving_parts.update(sim, ship_id)
	wake.update()
	far.update(sim)
	spray.update(sim)
	smoke.update(sim)
	var wind := sim.get_wind_at_body(ship_id)
	water.set_spray_wind(Vector2(wind.x, wind.z))
	_sync()
	cams.update(get_process_delta_time())
	_hud()

func _sync() -> void:
	pass

## Who drives, for the HUD.
func _pilot_text() -> String:
	return "Manual" if pack.has_propulsion() else ("No engine" if pack.has_rudder() else "No propulsion (drifting)")

func _has_autopilot() -> bool:
	return false

func _toggle_autopilot() -> void:
	pass

## The player gives an order: an autopilot that's driving lets go. The ship's orders stay as
## they are, so she carries on from where it left off.
func _take_over() -> void:
	pass

func _stop_all() -> void:
	_take_over()
	sim.stop_body(ship_id)

func _hud() -> void:
	var st := sim.get_body_state(ship_id)
	var fwd := -ship.transform.basis.z # x east, -z north
	hud.show_state({
		"pilot": _pilot_text(),
		"units": sim.get_body_units(ship_id),
		"helm": sim.get_body_helm(ship_id),
		"rudder_deg": st.get("rudder_deg", 0.0),
		"speed": st.get("surge", (st.velocity as Vector3).dot(fwd)), # through the water / over ground
		"heading_deg": rad_to_deg(atan2(fwd.x, -fwd.z)),
		"view": ["Orbit", "Helm", "On foot"][cams.mode],
		"time": sky.clock_text() if sky.available and sky.enabled else "",
		"time speed": _time_speed_text(),
		"aux": _aux_text(st),
		"graphics": "%s   F1: settings" % GraphicsQuality.name_of(graphics),
		"controls": cams.mode != ShipCameras.Mode.WALK, # the mouse looks around there
	})

# --- input -----------------------------------------------------------------------------------
func _unhandled_input(event : InputEvent) -> void:
	if settings.handle_input(event) or hud.handle_input(event) or cams.handle_input(event): return
	if not (event is InputEventKey and event.pressed): return # held keys repeat (engine, helm)
	if event.physical_keycode == KEY_G and not event.echo:
		graphics = ((graphics + 1) % GraphicsQuality.Level.size()) as GraphicsQuality.Level
		apply_graphics()
		settings.set_lighting(graphics)
		return
	if cams.mode == ShipCameras.Mode.WALK: return # WASD and Space walk
	_ship_key(event)

## Ship keys (outside the on-foot view).
func _ship_key(event : InputEventKey) -> void:
	if not pack.has_propulsion() and not pack.has_rudder(): return
	match event.physical_keycode:
		KEY_W, KEY_S:
			var step := 0.1 if event.physical_keycode == KEY_W else -0.1
			var side := -1 if event.shift_pressed else (1 if event.ctrl_pressed else 0)
			# With one engine on the centreline there are no sides to choose from.
			if not sim.get_body_units(ship_id).any(func(u): return u.type != "tunnel" and u.side == side): side = 0
			if side != 0: hud.linked = false
			_take_over()
			sim.nudge_body_engines(ship_id, step, side)
		KEY_Z, KEY_C:
			_take_over()
			sim.nudge_body_thrusters(ship_id, 0.25 if event.physical_keycode == KEY_C else -0.25)
		KEY_X:
			_take_over()
			sim.stop_body_thrusters(ship_id)
		KEY_A, KEY_D:
			_take_over()
			sim.nudge_body_helm(ship_id, 0.2 if event.physical_keycode == KEY_D else -0.2)
		KEY_SPACE:
			_stop_all()

# How fast time runs, when that isn't real time.
func _time_speed_text() -> String:
	if time_scale == 0.0: return "Paused"
	var wanted := String.num(time_scale).trim_suffix(".0")
	var reached := sim.get_speed_reached()
	if reached < 0.95 * time_scale: return "%.1fx (of %sx)" % [reached, wanted]
	return "" if time_scale == 1.0 else "%sx" % wanted

# The true wind of the moment, and water under the keel when it's shoal.
func _aux_text(st : Dictionary) -> String:
	var wind := sim.get_wind_at_body(ship_id)
	var text := "Wind %03d° %.0f kn" % [posmod(roundi(rad_to_deg(atan2(-wind.x, wind.z))), 360), wind.length() * 3600.0 / 1852.0]
	var depth : float = st.get("depth", 1e4)
	return text if depth >= 50.0 else text + "   Under keel %.1f m" % (depth - pack.loading.draft - float(st.get("squat", 0.0)))

func _vessel_chosen(_path : String) -> void:
	pass
