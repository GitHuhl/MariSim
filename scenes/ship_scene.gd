class_name ShipScene extends Node3D
## Shared by the playable ship scenes (harbour_slice, open_ocean): one ship from a vessel pack
## on the ocean of main.tscn, its waves, wake and spray, the views (ShipCameras), the HUD bar,
## the settings panel (F1: lighting, anti-aliasing, weather) and the ship's controls, on a
## fixed physics step.
##
## Keys: W/S engine order (twin screws: Shift+W/S port, Ctrl+W/S starboard), A/D helm (pod
## ships: the pods), Z/C bow thruster to port/starboard, X thrusters stop, Space stop all
## + midships; views 1 orbit (right mouse button
## held to orbit), 2 helm, 3 on foot; Tab HUD, G lighting preset, F1 settings.
##
## A subclass builds the world in _ready() between _begin_world() and _begin_ship(), and may
## override _controls(dt) (called every physics step), _sync() (every frame), _pilot_text(),
## _ship_key(event).

@export var ship_waves_enabled := true ## the eWave grid (heavy on software rendering)
@export var time_scale := 1.0 ## simulated seconds per real second

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var weather := Weather.new()
var sky := SkySystem.new()
var pack : VesselPack
var ship_id := -1
var ship : Node3D
var ship_waves := ShipWaves.new()
var wake := WakeRenderer.new()
var far := FarWaveRenderer.new()
var spray := SprayRenderer.new()
var cams := ShipCameras.new()
var hud := ShipHud.new()
var settings := SettingsPanel.new()
var graphics := GraphicsQuality.Level.LOW
var aa := GraphicsQuality.AA.AUTO
var render_scale := 0.0 ## 3D resolution (GraphicsQuality.SCALES); 0: the lighting level's
var max_rudder_deg := 35.0
var throttle := 0.0
var helm := 0.0
## Twin screws: each engine's order (-1..1); W/S set both, Shift+W/S port, Ctrl+W/S starboard.
var twin := false
var engine_port := 0.0
var engine_stbd := 0.0
## Tunnel (bow/stern) thrusters: one order for all (-1..1, + pushes the bow to starboard): Z/C/X.
var tunnel := 0.0
var _thrusters := [] # pack.thruster_settings(), in SimWorld's order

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
	max_rudder_deg = pack.propulsion_settings().get("max_rudder_deg", 35.0)
	twin = pack.is_twin_screw()
	_thrusters = pack.thruster_settings()
	add_child(hud)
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
	for n in [wake, far, spray]: GraphicsQuality.exclude_from_gi(n)
	add_child(settings)
	settings.setup(weather, sky, graphics, aa, vessel_paths, vessel_names, current_vessel)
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

## Put `graphics`, `aa` and `render_scale` into effect.
func apply_graphics() -> void:
	GraphicsQuality.apply(_environment(), get_viewport(), graphics, aa)
	GraphicsQuality.apply_scale(get_viewport(), graphics, render_scale)
	GraphicsQuality.apply_water(water, graphics)
	GraphicsQuality.apply_shadows(main.get_node("Sun"), graphics)
	GraphicsQuality.apply_shadows(sky.moon_light, graphics)

func _environment() -> Environment:
	return main.get_node("Environment").environment

# --- simulation loop -------------------------------------------------------------------------
var _accumulator := 0.0
## Longest frame (s) the physics catches up on; beyond it the sim runs slower than real time
## instead of piling up steps (each catch-up frame would be slower still: a death spiral).
const MAX_FRAME := 0.1

func _process(delta : float) -> void:
	if ship_id < 0: return
	var dt := sim.get_fixed_dt()
	_accumulator += minf(delta, MAX_FRAME) * time_scale
	while _accumulator >= dt:
		_controls(dt)
		sim.step()
		_accumulator -= dt
		if ship_waves_enabled: ship_waves.update()
	sync_visuals()

## Every physics step, before it: give the ship its orders. Default: the keyboard's.
func _controls(_dt : float) -> void:
	if not pack.has_propulsion(): return
	sim.set_body_controls(ship_id, throttle, helm)
	if twin: sim.set_body_engines(ship_id, engine_port, engine_stbd)
	for i in _thrusters.size():
		if _thrusters[i].type == "tunnel":
			# Bow thrusters push the bow the ordered way; a stern thruster the opposite.
			var at_bow : bool = (_thrusters[i].position as Vector3).z < 0.0
			sim.set_body_thruster(ship_id, i, tunnel if at_bow else -tunnel)
		else:
			# Pods: the throttle drives them, the helm turns them (thrust to port swings the bow
			# to starboard).
			sim.set_body_thruster(ship_id, i, throttle, -helm * 45.0)

func sync_visuals() -> void:
	water.set_wave_time(sim.get_time())
	sky.update(sim.get_time())
	ship.transform = sim.get_body_transform(ship_id)
	wake.update()
	far.update(sim)
	spray.update(sim)
	_sync()
	cams.update(get_process_delta_time())
	_hud()

func _sync() -> void:
	pass

## Who drives, for the HUD; null engine/helm orders show as "auto".
func _pilot_text() -> String:
	return "MANUAL" if pack.has_propulsion() else "NO PROPULSION (drifting)"

func _manual() -> bool:
	return true

func _hud() -> void:
	var st := sim.get_body_state(ship_id)
	var fwd := -ship.transform.basis.z # x east, -z north
	var manual := _manual()
	hud.show_state({
		"pilot": _pilot_text(),
		"engine": throttle if manual else null,
		"rpm": st.get("rpm", 0.0),
		"helm": helm if manual else null,
		"max_rudder_deg": max_rudder_deg,
		"rudder_deg": st.get("rudder_deg", 0.0),
		"speed": st.get("surge", (st.velocity as Vector3).dot(fwd)), # through the water / over ground
		"heading_deg": rad_to_deg(atan2(fwd.x, -fwd.z)),
		"view": ["1 ORBIT", "2 HELM", "3 ON FOOT"][cams.mode],
		"time": sky.clock_text() if sky.available and sky.enabled else "",
		"aux": _aux_text(st),
		"graphics": "%s / %s" % [GraphicsQuality.name_of(graphics), GraphicsQuality.AA_NAMES[aa]],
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
	match event.physical_keycode:
		KEY_W, KEY_S:
			var step := 0.1 if event.physical_keycode == KEY_W else -0.1
			if twin and event.shift_pressed:
				engine_port = clampf(engine_port + step, -1.0, 1.0)
			elif twin and event.ctrl_pressed:
				engine_stbd = clampf(engine_stbd + step, -1.0, 1.0)
			else:
				throttle = clampf(throttle + step, -1.0, 1.0)
				engine_port = throttle
				engine_stbd = throttle
		KEY_Z: tunnel = maxf(-1.0, tunnel - 0.25)
		KEY_C: tunnel = minf(1.0, tunnel + 0.25)
		KEY_X: tunnel = 0.0
		KEY_A: helm = maxf(-1.0, helm - 0.2)
		KEY_D: helm = minf(1.0, helm + 0.2)
		KEY_SPACE:
			throttle = 0.0
			helm = 0.0
			engine_port = 0.0
			engine_stbd = 0.0
			tunnel = 0.0

# Twin engines when split, thrusters when running, water under the keel when it's shoal.
func _aux_text(st : Dictionary) -> String:
	var parts : PackedStringArray = []
	if twin and absf(engine_port - engine_stbd) > 1e-3:
		parts.append("P %+d%% S %+d%%" % [roundi(engine_port * 100.0), roundi(engine_stbd * 100.0)])
	for t in st.get("thrusters", []):
		if absf(t.level) > 0.01:
			parts.append("%s %d%% %s" % ["THR" if t.type == "tunnel" else "POD", roundi(absf(t.level) * 100.0),
					("STBD" if t.level > 0.0 else "PORT") if t.type == "tunnel" else ("%+d°" % roundi(t.angle_deg))])
	var depth : float = st.get("depth", 1e4)
	if depth < 50.0:
		parts.append("UKC %.1f m" % (depth - pack.loading.draft - float(st.get("squat", 0.0))))
	return "  ".join(parts)

func _vessel_chosen(_path : String) -> void:
	pass
