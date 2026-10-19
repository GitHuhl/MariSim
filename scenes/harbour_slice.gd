extends Node3D
## The vertical slice (plan step 9): the demo coaster moored in the demo harbour, two tugs,
## mooring lines. Drive her yourself, or let the pilot take her out to sea and back to her
## berth.
##
## Keys: W/S engine order up/down, A/D helm, Space stop + midships, P pilot on/off.
## Views (ShipCameras): 1 orbit (hold right mouse button to orbit, wheel/R/F distance, Q/E
## turn), 2 helm (hold right mouse button to look around), 3 on foot (WASD, Shift, Space,
## mouse; the ship's keys pause while you walk). Tab hides the HUD bar, G cycles the lighting
## preset (GraphicsQuality: LOW / MEDIUM / HIGH with SDFGI; starts HIGH on a discrete GPU).
## Run: godot4 --path . res://scenes/harbour_slice.tscn

const HARBOUR := "res://harbours/demo/harbour.geojson"
const PACK := "res://vessels/marisim.demo_coaster"
const ORIGIN := [512345.0, 0.0, -2345678.0] # world position of the harbour reference

@export var autopilot := true
@export var ship_waves_enabled := true ## the eWave grid (heavy on software rendering)
@export var calm := true ## harbour weather: low swell
@export var time_scale := 1.0 ## simulated seconds per real second (tests run the whole trip fast)

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var harbour : HarbourData
var view := HarbourView.new()
var pack : VesselPack
var ship_id := -1
var ship : Node3D
var pilot : HarbourPilot
var ship_waves := ShipWaves.new()
var wake := WakeRenderer.new()
var far := FarWaveRenderer.new()
var spray := SprayRenderer.new()
var props := Node3D.new() # lines and tugs
var line_mesh := MeshInstance3D.new()
var tug_nodes := []
var cams := ShipCameras.new()
var hud := ShipHud.new()
var graphics := GraphicsQuality.Level.LOW
var max_rudder_deg := 35.0
var throttle := 0.0
var helm := 0.0

func _ready() -> void:
	main.should_render_imgui = false
	if calm:
		for params in water.parameters:
			params.displacement_scale *= 0.2
			params.normal_scale *= 0.6
			params.wind_speed = maxf(2.0, params.wind_speed * 0.35)
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	harbour = HarbourData.load_file(HARBOUR, ORIGIN[0], ORIGIN[2])
	for e in harbour.errors: push_error(e)
	sim.set_obstacles(harbour.obstacles)
	add_child(view)
	view.build(harbour.obstacles)

	pack = VesselPack.open(ProjectSettings.globalize_path(PACK))
	if not pack.load_pack():
		push_error(pack.report())
		return
	_spawn_moored()
	max_rudder_deg = pack.propulsion_settings().get("max_rudder_deg", 35.0)
	add_child(hud)
	graphics = GraphicsQuality.auto_level()
	GraphicsQuality.apply(_environment(), get_viewport(), graphics)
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
		ship_waves.set_obstacles(harbour.obstacles)
		ship_waves.track(ship_id, true)
	add_child(wake)
	wake.track(sim, ship_id)
	add_child(far)
	add_child(spray)
	add_child(props)
	line_mesh.mesh = ImmediateMesh.new()
	var lm := StandardMaterial3D.new()
	lm.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	lm.albedo_color = Color(0.95, 0.85, 0.55)
	line_mesh.material_override = lm
	props.add_child(line_mesh)
	for i in 2:
		var tug := MeshInstance3D.new()
		var hull := SimWorld.make_ship_hull(24.0, 9.0, 4.0)
		tug.mesh = HullVisual.build(hull.vertices, hull.indices, Color(0.85, 0.3, 0.1))
		props.add_child(tug)
		tug_nodes.append(tug)
	GraphicsQuality.dynamic_gi(props)
	for n in [wake, far, spray]: GraphicsQuality.exclude_from_gi(n)

func _environment() -> Environment:
	return main.get_node("Environment").environment

func _spawn_moored() -> void:
	pilot = HarbourPilot.moor(sim, pack, harbour, "berth 1", "sea trial")
	ship_id = pilot.ship
	ship = pack.instantiate_visual()
	add_child(ship)

var _accumulator := 0.0
## Longest frame (s) the physics catches up on; beyond it the sim runs slower than real time
## instead of piling up steps (each catch-up frame would be slower still: a death spiral).
const MAX_FRAME := 0.1

func _process(delta : float) -> void:
	if ship_id < 0: return
	# Fixed steps; the pilot gives its orders every step.
	var dt := sim.get_fixed_dt()
	_accumulator += minf(delta, MAX_FRAME) * time_scale
	while _accumulator >= dt:
		if autopilot:
			pilot.update(dt)
		else:
			sim.set_body_controls(ship_id, throttle, helm)
		sim.step()
		_accumulator -= dt
		if ship_waves_enabled: ship_waves.update()
	sync_visuals()

func sync_visuals() -> void:
	water.set_wave_time(sim.get_time())
	ship.transform = sim.get_body_transform(ship_id)
	wake.update()
	far.update(sim)
	spray.update(sim)
	view.update(sim.get_origin())
	var im : ImmediateMesh = line_mesh.mesh
	im.clear_surfaces()
	var any := false
	for l in sim.get_mooring_lines():
		if l.released or l.parted: continue
		if not any:
			im.surface_begin(Mesh.PRIMITIVE_LINES)
			any = true
		im.surface_add_vertex(l.fairlead)
		im.surface_add_vertex(l.bollard)
	if any: im.surface_end()
	var tugs := sim.get_tugs()
	for i in tug_nodes.size():
		var t : Dictionary = tugs[i]
		var push_dir := Vector3(cos(t.direction), 0.0, sin(t.direction))
		# The tug sits on the side it pushes from (or tows from), bow toward the ship.
		var pos : Vector3 = t.point - push_dir * (0.5 * pilot.beam + 14.0)
		pos.y = 0.0
		tug_nodes[i].transform = Transform3D(Basis(Vector3.UP, atan2(push_dir.x, push_dir.z) + PI), pos)
		tug_nodes[i].visible = t.force > 1000.0 or pilot.phase in [HarbourPilot.Phase.LET_GO, HarbourPilot.Phase.BERTH, HarbourPilot.Phase.MAKE_FAST]
	cams.update(get_process_delta_time())
	_hud()

func _hud() -> void:
	var st := sim.get_body_state(ship_id)
	var fwd := -ship.transform.basis.z # x east, -z north
	var phase : String = HarbourPilot.Phase.keys()[pilot.phase]
	hud.show_state({
		"pilot": "AUTOPILOT: %s" % phase if autopilot else "MANUAL",
		"engine": null if autopilot else throttle,
		"rpm": st.get("rpm", 0.0),
		"helm": null if autopilot else helm,
		"max_rudder_deg": max_rudder_deg,
		"rudder_deg": st.get("rudder_deg", 0.0),
		"speed": st.get("surge", 0.0),
		"heading_deg": rad_to_deg(atan2(fwd.x, -fwd.z)),
		"view": ["1 ORBIT", "2 HELM", "3 ON FOOT"][cams.mode],
		"graphics": GraphicsQuality.name_of(graphics),
	})

func _unhandled_input(event : InputEvent) -> void:
	if hud.handle_input(event) or cams.handle_input(event): return
	if event is InputEventKey and event.pressed and not event.echo and event.physical_keycode == KEY_G:
		graphics = ((graphics + 1) % GraphicsQuality.Level.size()) as GraphicsQuality.Level
		GraphicsQuality.apply(_environment(), get_viewport(), graphics)
		return
	if not (event is InputEventKey and event.pressed): return
	if cams.mode == ShipCameras.Mode.WALK: return # WASD and Space walk
	match event.keycode:
		KEY_W: throttle = minf(1.0, throttle + 0.1)
		KEY_S: throttle = maxf(-1.0, throttle - 0.1)
		KEY_A: helm = maxf(-1.0, helm - 0.2)
		KEY_D: helm = minf(1.0, helm + 0.2)
		KEY_SPACE:
			throttle = 0.0
			helm = 0.0
		KEY_P: autopilot = not autopilot
