extends ShipScene
## The vertical slice (plan step 9): the demo coaster moored in the demo harbour, two tugs,
## mooring lines. Drive her yourself, or let the pilot take her out to sea and back to her
## berth.
##
## Keys (see ShipScene): W/S engine order, A/D helm, Space stop + midships, P pilot on/off
## (any order given by hand takes over from the pilot), L let go the mooring lines; views 1 orbit (hold the right mouse button to orbit, wheel/R/F distance, Q/E turn), 2 helm
## (right mouse button looks around), 3 on foot (WASD, Shift, Space, mouse; the ship's keys
## pause while you walk); Tab HUD, G lighting preset, F1 settings (lighting,
## anti-aliasing, weather).
## Run: godot4 --path . res://scenes/harbour_slice.tscn

const HARBOUR := "res://harbours/demo/harbour.geojson"
const PACK := "res://vessels/marisim.demo_coaster"
const ORIGIN := [512345.0, 0.0, -2345678.0] # world position of the harbour reference

@export var autopilot := true
@export var calm := true ## harbour weather: the Calm preset (else main.tscn's moderate sea)

var harbour : HarbourData
var view := HarbourView.new()
var pilot : HarbourPilot
var props := Node3D.new() # lines and tugs
var line_mesh := MeshInstance3D.new()
var tug_nodes := []

func _ready() -> void:
	_begin_world(ORIGIN)
	if calm: weather.set_preset(0)
	apply_weather()

	harbour = HarbourData.load_file(HARBOUR, ORIGIN[0], ORIGIN[2])
	for e in harbour.errors: push_error(e)
	# The sky (Sun, Moon, stars) over the harbour's own coordinates.
	sky.set_latitude(harbour._lat0)
	sky.set_longitude(harbour._lon0)
	sim.set_obstacles(harbour.obstacles)
	add_child(view)
	view.build(harbour.obstacles)

	pack = VesselPack.open(ProjectSettings.globalize_path(PACK))
	if not pack.load_pack():
		push_error(pack.report())
		return
	pilot = HarbourPilot.moor(sim, pack, harbour, "berth 1", "sea trial")
	ship_id = pilot.ship
	ship = pack.instantiate_visual()
	add_child(ship)
	_begin_ship(harbour.obstacles)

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

func _controls(dt : float) -> void:
	if autopilot: pilot.update(dt) # gives the ship its orders every step

func _has_autopilot() -> bool:
	return true

func _toggle_autopilot() -> void:
	if autopilot: _take_over()
	else: autopilot = true

func _take_over() -> void:
	if not autopilot: return
	autopilot = false
	pilot.stand_down()

func _pilot_text() -> String:
	return "Autopilot: %s (P)" % String(HarbourPilot.Phase.keys()[pilot.phase]).to_lower().replace("_", " ") if autopilot else "Manual (P)"

func _aux_text(st : Dictionary) -> String:
	if not autopilot and pilot.is_fast(): return "Moored: L lets go   " + super(st)
	return super(st)

func _sync() -> void:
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

func _ship_key(event : InputEventKey) -> void:
	if event.physical_keycode == KEY_P and not event.echo:
		_toggle_autopilot()
		return
	if event.physical_keycode == KEY_L and not event.echo:
		_take_over()
		pilot.let_go_lines()
		return
	super(event)
