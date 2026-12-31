class_name VesselPack extends RefCounted
## A vessel pack (docs/VESSELS.md): a folder with a glTF model and optional vessel.cfg /
## dynamics.cfg. A folder holding only a .glb (or a bare .glb path) also works: everything the
## cfg files don't say is estimated from the model and can be written out for editing.
##
##   var pack := VesselPack.open("/path/to/my_tug")
##   if pack.load_pack():
##       var id := pack.spawn(sim, PackedFloat64Array([x, 0.0, z]), yaw)
##       var node := pack.instantiate_visual()   # follow sim.get_body_transform(id)

## Mesh nodes used as the physics hull and never rendered (lower-case glob patterns).
const COLLISION_NODE_PATTERNS := ["physics_hull*", "*_physics", "col_*", "*-col", "*-colonly", "*-convcolonly"]
## Mesh nodes people on board walk on and bump into, never rendered (docs/VESSELS.md). Without
## one, the rendered model is walked on.
const WALK_NODE_PATTERNS := ["walk_collision*"]
## Empties (docs/VESSELS.md): the helm viewpoint and where people on foot start.
const BRIDGE_NODE := "camera_bridge"
const CREW_SPAWN_NODE := "spawn_crew"
const MODEL_EXTENSIONS := ["glb", "gltf"]
const TRUSTED_PACKS_FILE := "user://trusted_vessel_packs.cfg"
const WATER_DENSITY := 1025.0

var path := "" ## pack folder (or the .glb for a bare model)
var id := ""
var display_name := ""
var author := ""
var license := ""
var version := ""
var category := ""
var visual_file := ""

var vessel_cfg := ConfigFile.new()
var dynamics_cfg := ConfigFile.new()
var has_vessel_cfg := false
var has_dynamics_cfg := false
var has_scripts := false
var scripts_trusted := false

var hull := {} ## SimWorld.hull_from_mesh() result: vessel-frame physics hull and framing
var hull_source := "" ## where the physics hull came from, for reports
var collision_nodes : PackedStringArray = [] ## nodes hidden from rendering
var model_to_vessel := Transform3D.IDENTITY
var loading := {} ## mass, centre_of_gravity, gyration, gm, ...
var estimated : PackedStringArray = [] ## quantities that were estimated, not given
var warnings : PackedStringArray = []
var errors : PackedStringArray = []

var _windage := {}
var _model_props := []
var _model_outboards := []
var _model_rudders := []
var _gltf_state : GLTFState
var _visual_template : Node3D

func _notification(what : int) -> void:
	if what == NOTIFICATION_PREDELETE and is_instance_valid(_visual_template):
		_visual_template.free()

## Where packs are looked for, in override order (docs/VESSELS.md).
static func search_paths() -> PackedStringArray:
	var dirs : PackedStringArray = [ProjectSettings.globalize_path("res://vessels")]
	var data_home := OS.get_environment("XDG_DATA_HOME")
	if data_home.is_empty(): data_home = OS.get_environment("HOME").path_join(".local/share")
	dirs.append(data_home.path_join("marisim/vessels"))
	var args := OS.get_cmdline_user_args()
	for i in args.size() - 1:
		if args[i] == "--vessels": dirs.append(args[i + 1])
	return dirs

## Every pack folder under the search paths (later folders override earlier ones by id).
static func scan(dirs := search_paths()) -> Array[VesselPack]:
	var by_id := {}
	for dir in dirs:
		var d := DirAccess.open(dir)
		if d == null: continue
		for sub in d.get_directories():
			var pack := VesselPack.open(dir.path_join(sub))
			if pack.load_pack(): by_id[pack.id] = pack
			else: printerr("marisim: ship left out: %s\n  %s" % [pack.folder(), "\n  ".join(pack.errors)])
	var out : Array[VesselPack] = []
	for key in by_id: out.append(by_id[key])
	return out

static func open(pack_path : String) -> VesselPack:
	var p := VesselPack.new()
	p.path = pack_path
	return p

static func is_collision_node(node_name : String) -> bool:
	var n := node_name.to_lower()
	for pattern in COLLISION_NODE_PATTERNS:
		if n.match(pattern): return true
	return false

static func is_walk_node(node_name : String) -> bool:
	var n := node_name.to_lower()
	for pattern in WALK_NODE_PATTERNS:
		if n.match(pattern): return true
	return false

## prop1, prop2 and so on: a propeller, turned about its origin. Its number, or 0.
static func propeller_number(node_name : String) -> int:
	return _numbered(node_name, "prop")

## outboard1, outboard2 and so on: a motor that steers by turning about its origin.
static func outboard_number(node_name : String) -> int:
	return _numbered(node_name, "outboard")

## rudder1, rudder2 and so on: turned by the helm about its origin.
static func rudder_number(node_name : String) -> int:
	return _numbered(node_name, "rudder")

## smoke1, smoke2 and so on: smoke comes out at its origin. Its number, or 0.
static func smoke_number(node_name : String) -> int:
	return _numbered(node_name, "smoke")

static func _numbered(node_name : String, kind : String) -> int:
	var digits := node_name.to_lower().trim_prefix(kind)
	return int(digits) if digits != node_name.to_lower() and digits.is_valid_int() and int(digits) > 0 else 0

## Never rendered: physics hull and walk collision meshes.
static func is_hidden_node(node_name : String) -> bool:
	return is_collision_node(node_name) or is_walk_node(node_name)

func folder() -> String:
	return path.get_base_dir() if _is_bare_model() else path

func _is_bare_model() -> bool:
	return path.get_extension().to_lower() in MODEL_EXTENSIONS

## Reads cfg files, loads the model, builds the physics hull and loading. false on errors.
func load_pack() -> bool:
	errors.clear()
	warnings.clear()
	estimated.clear()
	var dir := folder()
	has_vessel_cfg = not _is_bare_model() and vessel_cfg.load(dir.path_join("vessel.cfg")) == OK
	has_dynamics_cfg = not _is_bare_model() and dynamics_cfg.load(dir.path_join("dynamics.cfg")) == OK

	var fallback_name := path.get_file().get_basename() if _is_bare_model() else path.trim_suffix("/").get_file()
	id = vessel_cfg.get_value("vessel", "id", "local." + fallback_name.to_snake_case())
	display_name = vessel_cfg.get_value("vessel", "name", fallback_name.capitalize())
	author = vessel_cfg.get_value("vessel", "author", "")
	license = vessel_cfg.get_value("vessel", "license", "")
	version = vessel_cfg.get_value("vessel", "version", "")
	category = vessel_cfg.get_value("vessel", "category", "")
	var format_version : int = vessel_cfg.get_value("vessel", "format_version", 1)
	if format_version > 1: warnings.append("format_version %d is newer than this simulator understands (1)" % format_version)
	if has_vessel_cfg and license.is_empty(): warnings.append("no license in vessel.cfg: the pack can't be redistributed")

	visual_file = path if _is_bare_model() else _find_model(dir)
	if visual_file.is_empty():
		errors.append("no .glb/.gltf model found (set [model] visual in vessel.cfg)")
		return false

	_check_scripts(dir)
	if not _load_model(): return false
	if not _build_hull(): return false
	_build_loading()
	_find_propellers()
	return errors.is_empty()

func _find_model(dir : String) -> String:
	var given : String = vessel_cfg.get_value("model", "visual", "")
	if not given.is_empty():
		var p := dir.path_join(given)
		if FileAccess.file_exists(p): return p
		errors.append("[model] visual = \"%s\" not found" % given)
		return ""
	for sub in ["", "model"]:
		var d := DirAccess.open(dir.path_join(sub))
		if d == null: continue
		var files := d.get_files()
		files.sort()
		for f in files:
			if f.get_extension().to_lower() in MODEL_EXTENSIONS: return dir.path_join(sub).path_join(f)
	return ""

func _check_scripts(dir : String) -> void:
	var d := DirAccess.open(dir.path_join("scripts"))
	has_scripts = d != null and Array(d.get_files()).any(func(f): return f.get_extension() == "gd")
	if not has_scripts: return
	var trusted := ConfigFile.new()
	trusted.load(TRUSTED_PACKS_FILE)
	scripts_trusted = trusted.get_value("trusted", id, false)
	if not scripts_trusted:
		warnings.append("pack contains scripts; they stay disabled until the pack is trusted (scripts are code: only trust packs you know)")

func _load_model() -> bool:
	var doc := GLTFDocument.new()
	_gltf_state = GLTFState.new()
	var err := doc.append_from_file(visual_file, _gltf_state, 0, visual_file.get_base_dir())
	if err != OK:
		errors.append("could not read %s (error %d)" % [visual_file.get_file(), err])
		return false
	if is_instance_valid(_visual_template): _visual_template.free()
	_visual_template = doc.generate_scene(_gltf_state)
	if _visual_template == null:
		errors.append("%s contains no scene" % visual_file.get_file())
		return false
	_draw_both_sides(_visual_template)
	return true

## Ship models are full of open shells and single-sheet plating (hulls without a deck, railings,
## bulwarks), often with some faces wound the wrong way. Drawn one-sided, as glTF materials are
## unless marked double-sided, those vanish from one side and the ship looks half missing.
static func _draw_both_sides(model : Node) -> void:
	for node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null: continue
		for s in mi.mesh.get_surface_count():
			var material := mi.get_active_material(s)
			if material == null:
				material = StandardMaterial3D.new()
				mi.mesh.surface_set_material(s, material)
			if material is BaseMaterial3D:
				(material as BaseMaterial3D).cull_mode = BaseMaterial3D.CULL_DISABLED

## Triangles in the model frame of the physics hull nodes ("physics"), the walk collision nodes
## ("walk"), everything `within` a propeller, outboard or rudder ("propeller") or the other rendered
## meshes ("visual").
func _collect_triangles(kind : String, within : Node = null) -> PackedVector3Array:
	var out := PackedVector3Array()
	var stack : Array[Node] = [within if within != null else _visual_template]
	while not stack.is_empty():
		var node : Node = stack.pop_back()
		if kind != "propeller" and (propeller_number(node.name) > 0 or outboard_number(node.name) > 0 or rudder_number(node.name) > 0): continue
		stack.append_array(node.get_children())
		var mi := node as MeshInstance3D
		if mi == null or mi.mesh == null: continue
		var node_kind := "physics" if is_collision_node(mi.name) else ("walk" if is_walk_node(mi.name) else ("propeller" if kind == "propeller" else "visual"))
		if node_kind != kind: continue
		var xf := _model_transform(mi)
		for s in mi.mesh.get_surface_count():
			if mi.mesh.surface_get_primitive_type(s) != Mesh.PRIMITIVE_TRIANGLES: continue
			var arrays := mi.mesh.surface_get_arrays(s)
			var verts : PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var idx = arrays[Mesh.ARRAY_INDEX]
			if idx == null or idx.is_empty():
				for v in verts: out.append(xf * v)
			else:
				for i in idx: out.append(xf * verts[i])
	return out

func _model_transform(node : Node3D) -> Transform3D:
	return transform_within(node, _visual_template)

## `node`'s transform in `root`'s frame, without either being in the scene tree.
static func transform_within(node : Node3D, root : Node) -> Transform3D:
	var xf := Transform3D.IDENTITY
	var n : Node = node
	while n != null and n != root:
		if n is Node3D: xf = (n as Node3D).transform * xf
		n = n.get_parent()
	return xf

func _build_hull() -> bool:
	var options := {
		"scale": float(vessel_cfg.get_value("model", "scale", 1.0)),
		"bow": String(vessel_cfg.get_value("model", "bow_axis", "auto")),
	}
	var old_guess := _bow_was_guessed_by_old_version()
	if old_guess: options.bow = "auto"
	if vessel_cfg.has_section_key("model", "deck_height"): options["deck_y"] = float(vessel_cfg.get_value("model", "deck_height"))

	collision_nodes.clear()
	for node in _visual_template.find_children("*", "MeshInstance3D", true, false):
		if is_collision_node(node.name): collision_nodes.append(node.name)

	var tris := _collect_triangles("physics")
	if not tris.is_empty():
		options["keep_if_closed"] = true
		hull = SimWorld.hull_from_mesh(tris, options)
		if hull.ok:
			hull_source = "collision node %s, %s" % [", ".join(collision_nodes), "used as modelled" if not hull.lofted else "not closed: lofted"]
			if hull.lofted: warnings.append("physics hull node %s is not a closed mesh; it was lofted instead" % ", ".join(collision_nodes))
	if hull.is_empty() or not hull.ok:
		tris = _collect_triangles("visual")
		if tris.is_empty():
			errors.append("the model contains no triangle meshes")
			return false
		options.erase("keep_if_closed")
		hull = SimWorld.hull_from_mesh(tris, options)
		hull_source = "lofted from the visual model (add a 'physics_hull' mesh to control it)"
		if not hull.ok:
			errors.append("could not build a physics hull: %s" % hull.error)
			return false
	if old_guess:
		if hull.finer_end == "-z":
			_turn_saved_loading()
			warnings.append("vessel.cfg holds a wrong bow_axis guess from an older MariSim; using \"+z\" (Blender's Front view). Delete the bow_axis line and check centre_of_gravity in dynamics.cfg")
		else: # not what the old version would have guessed: someone chose it
			options.bow = "-z"
			hull = SimWorld.hull_from_mesh(tris, options)
	if hull.bow_guessed:
		warnings.append("bow direction guessed (%s): set [model] bow_axis in vessel.cfg if the ship sails backwards" % hull.bow)
	var scale : float = options.scale
	model_to_vessel = Transform3D(Basis(Vector3.UP, hull.yaw).scaled(Vector3.ONE * scale), hull.offset)
	if hull.length < 2.0 or hull.length > 500.0:
		warnings.append("hull length %.1f m looks wrong: is the model in metres? (set [model] scale)" % hull.length)
	return true

## Older versions took the finer end of the hull as the bow, and saved that in vessel.cfg with a
## comment saying "(detected". For a ship from Blender with a full bow it's the wrong end.
func _bow_was_guessed_by_old_version() -> bool:
	if String(vessel_cfg.get_value("model", "bow_axis", "")).to_lower() != "-z": return false
	for line in FileAccess.get_file_as_string(folder().path_join("vessel.cfg")).split("\n"):
		if line.strip_edges().begins_with("bow_axis"): return line.contains("(detected")
	return false

## The centre of gravity saved with that guess was measured with the ship the wrong way round.
func _turn_saved_loading() -> void:
	if not dynamics_cfg.has_section_key("hydrostatics", "centre_of_gravity"): return
	var c : Vector3 = dynamics_cfg.get_value("hydrostatics", "centre_of_gravity")
	dynamics_cfg.set_value("hydrostatics", "centre_of_gravity", Vector3(-c.x, c.y, -c.z))

func _build_loading() -> void:
	var v : PackedVector3Array = hull.vertices
	var i : PackedInt32Array = hull.indices
	var draft : float
	if dynamics_cfg.has_section_key("hydrostatics", "draft"):
		draft = dynamics_cfg.get_value("hydrostatics", "draft")
	elif dynamics_cfg.has_section_key("hydrostatics", "mass"):
		draft = _draft_for_mass(float(dynamics_cfg.get_value("hydrostatics", "mass")))
	else:
		draft = 0.55 * hull.depth
		estimated.append("draft")
	if draft <= 0.0 or draft >= hull.depth:
		warnings.append("draft %.2f m is outside the hull (depth %.2f m)" % [draft, hull.depth])
		draft = clampf(draft, 0.05 * hull.depth, 0.95 * hull.depth)

	if dynamics_cfg.has_section_key("hydrostatics", "centre_of_gravity"):
		loading = SimWorld.evaluate_loading(v, i, draft, dynamics_cfg.get_value("hydrostatics", "centre_of_gravity"))
	else:
		loading = SimWorld.estimate_loading(v, i, draft, float(dynamics_cfg.get_value("hydrostatics", "gm", -1.0)))
		estimated.append("centre_of_gravity")
	if dynamics_cfg.has_section_key("hydrostatics", "gyration"):
		loading.gyration = dynamics_cfg.get_value("hydrostatics", "gyration")
	else:
		estimated.append("gyration")
	if loading.gm < 0.0:
		errors.append("GM is %.2f m: this loading capsizes (lower centre_of_gravity)" % loading.gm)
	elif loading.gm < 0.15:
		warnings.append("GM is only %.2f m: very tender, rolls heavily" % loading.gm)

func _draft_for_mass(mass : float) -> float:
	var lo := 0.0
	var hi : float = hull.depth
	for k in 40:
		var mid := 0.5 * (lo + hi)
		if WATER_DENSITY * SimWorld.get_displaced_volume(hull.vertices, hull.indices, mid) < mass: lo = mid
		else: hi = mid
	return 0.5 * (lo + hi)

## Adds the vessel to `sim` floating upright at its draft. position: world x, (ignored), z.
func spawn(sim : SimWorld, position : PackedFloat64Array, yaw : float) -> int:
	var at := PackedFloat64Array([position[0], -loading.draft, position[2]])
	var body := sim.add_hull_body(hull.vertices, hull.indices, loading.mass, loading.centre_of_gravity, loading.gyration, at, yaw)
	if body >= 0 and dynamics_cfg.has_section("wake"):
		sim.set_body_wake(body, dynamics_cfg.get_value("wake", "start_width", 0.7 * hull.beam),
				dynamics_cfg.get_value("wake", "spread", 0.3 * hull.beam), dynamics_cfg.get_value("wake", "max_age", 240.0))
	if body >= 0 and dynamics_cfg.has_section("effects"):
		var effects := {}
		for key in dynamics_cfg.get_section_keys("effects"):
			effects[key] = dynamics_cfg.get_value("effects", key)
		sim.set_body_effects(body, effects)
	if body >= 0:
		var positions := PackedVector3Array()
		var directions := PackedVector3Array()
		for p in smoke_points():
			positions.append(p.position)
			directions.append(p.direction)
		sim.set_body_smoke(body, positions, directions, float(dynamics_cfg.get_value("effects", "smoke", 1.0)),
				float(dynamics_cfg.get_value("effects", "smoke_width", 0.0)))
		var w := windage()
		sim.set_body_windage(body, w.lateral, w.frontal, w.centre)
	if body >= 0 and (has_propulsion() or has_rudder()):
		sim.enable_body_propulsion(body, propulsion_settings())
		for t in thruster_settings():
			sim.add_body_thruster(body, t)
	return body

## The model's smoke1, smoke2 and so on, by number: { node (its name), position (its origin),
## direction (the way the smoke blows: the object's own up, Z in Blender) }. Vessel frame.
func smoke_points() -> Array:
	var out := []
	for node in _visual_template.find_children("*", "Node3D", true, false):
		if smoke_number(node.name) == 0: continue
		var xf := model_to_vessel * _model_transform(node)
		out.append({ "node": String(node.name), "position": xf.origin, "direction": xf.basis.y.normalized() })
	out.sort_custom(func(a, b): return smoke_number(a.node) < smoke_number(b.node))
	return out

## True when the model has propellers or dynamics.cfg describes one ([propulsion.*]): the vessel
## then manoeuvres with the MMG model (engine and helm via SimWorld.set_body_controls).
func has_propulsion() -> bool:
	return not shafts().is_empty() or not _propellers().is_empty() or not thruster_settings().is_empty()

## The model's prop1, prop2 and so on, by number: { node (its name), position (its origin), axis
## (its shaft line, toward the bow), diameter (m, 0: no mesh), turn (+1 clockwise seen from astern
## when going ahead, or -1), shaft (index in shafts(), -1: nothing drives it) }. Vessel frame.
func model_propellers() -> Array:
	return _model_props

func _find_propellers() -> void:
	_model_props.clear()
	_find_outboards()
	_find_rudders()
	for node in _visual_template.find_children("*", "Node3D", true, false):
		if propeller_number(node.name) == 0: continue
		var xf := model_to_vessel * _model_transform(node)
		# The shaft is the one of the object's own axes that lies nearest the ship's length: Y in
		# Blender, unless the object was turned to face that way.
		var axis := Vector3.ZERO
		for k in 3:
			var a : Vector3 = xf.basis[k].normalized()
			if absf(a.z) > absf(axis.z): axis = a
		if axis.z > 0.0: axis = -axis
		var tris := _collect_triangles("propeller", node)
		for i in tris.size(): tris[i] = model_to_vessel * tris[i]
		var shape := SimWorld.measure_propeller(tris, xf.origin, axis)
		var p := { "node": String(node.name), "position": xf.origin, "axis": axis, "diameter": shape.diameter, "turn": shape.turn, "shaft": -1, "outboard": -1 }
		for k in _model_outboards.size():
			if _model_outboards[k].source.is_ancestor_of(node):
				p.outboard = k
				_model_outboards[k].position.y = p.position.y # where it pushes
		if absf(p.position.x) < 0.01: p.position.x = 0.0 # on the centreline
		if p.turn == 0: p.turn = -1 if p.position.x < 0.0 else 1 # twin screws turn outward
		if shape.off_centre > 0.25:
			warnings.append("%s turns about its origin, which isn't at its centre: move the origin onto the shaft (in Blender: Object > Set Origin)" % p.node)
		elif p.diameter > hull.depth:
			warnings.append("%s is %.1f m across, more than the hull's depth: is it a propeller?" % [p.node, p.diameter])
		_model_props.append(p)
	_model_props.sort_custom(func(a, b): return propeller_number(a.node) < propeller_number(b.node))
	if _uses_model_propellers():
		var order := range(_model_props.size()).filter(func(i): return _model_props[i].outboard < 0)
		order.sort_custom(func(a, b):
			var dx : float = _model_props[a].position.x - _model_props[b].position.x
			return dx < 0.0 if not is_zero_approx(dx) else a < b)
		for i in order.size(): _model_props[order[i]].shaft = i

## The model's propellers get engines, unless the ship is driven by pods.
func _uses_model_propellers() -> bool:
	return _model_props.any(func(p): return p.outboard < 0) and (not _propellers().is_empty() or \
			_sections(["azimuth"] if not _model_outboards.is_empty() else ["azimuth", "outboard"]).is_empty())

## The model's outboard1, outboard2 and so on, port to starboard: { node (its name), source (in the
## template), position (its origin, at the height it pushes), axis (what it swings about, upward) }.
## Vessel frame. They are the last of the ship's thrusters, in this order.
func model_outboards() -> Array:
	return _model_outboards

func _find_outboards() -> void:
	_model_outboards.clear()
	for node in _visual_template.find_children("*", "Node3D", true, false):
		if outboard_number(node.name) == 0: continue
		var xf := model_to_vessel * _model_transform(node)
		var at := xf.origin
		if absf(at.x) < 0.01: at.x = 0.0 # on the centreline
		var tris := _collect_triangles("propeller", node)
		if not tris.is_empty(): # without a propeller of its own: near the foot of the leg
			var low := INF
			for v in tris: low = minf(low, (model_to_vessel * v).y)
			at.y = lerpf(low, at.y, 0.2)
		_model_outboards.append({ "node": String(node.name), "source": node, "position": at, "axis": _upright(xf), "area": _side_area(tris, xf.origin.y) })
	_model_outboards.sort_custom(func(a, b):
		if not is_equal_approx(a.position.x, b.position.x): return a.position.x < b.position.x
		return outboard_number(a.node) < outboard_number(b.node))

## Steered by outboards alone: no propeller of the ship's own and no rudder described.
func _steers_by_outboards() -> bool:
	return thruster_settings().any(func(t): return t.has("outboard")) and _propellers().is_empty() \
			and not _uses_model_propellers() and _first_section("rudder") == "" and _model_rudders.is_empty()

## [propulsion.*] sections of the given types.
func _sections(types : Array) -> PackedStringArray:
	var out : PackedStringArray = []
	for section in dynamics_cfg.get_sections():
		if (section == "propulsion" or section.begins_with("propulsion.")) and \
				String(dynamics_cfg.get_value(section, "type", "propeller")) in types:
			out.append(section)
	return out

## Every placed propeller, port to starboard: { position (vessel frame), diameter (m, only if
## measured) }. From the model if it has any, else the positions of the [propulsion.*] sections.
## Empty: at most one, on the centreline.
func shafts() -> Array:
	var out := []
	if _uses_model_propellers():
		for p in _model_props:
			if p.outboard >= 0: continue
			var s := { "position": p.position }
			if p.diameter > 0.0: s.diameter = p.diameter
			out.append(s)
	else:
		var props := _propellers()
		if props.size() < 2 or not Array(props).any(func(s): return dynamics_cfg.has_section_key(s, "position")): return []
		for section in props: out.append({ "position": dynamics_cfg.get_value(section, "position", Vector3.ZERO) })
	if out.size() > 1: out.sort_custom(func(a, b): return a.position.x < b.position.x)
	return out

## True when the helm turns a rudder: she has one of her own, or an engine and so an estimated one.
func has_rudder() -> bool:
	return not _model_rudders.is_empty() or _first_section("rudder") != "" or not shafts().is_empty() or not _propellers().is_empty()

## The model's rudder1, rudder2 and so on, by number: { node (its name), position (its origin), axis
## (its stock, upward), area (m^2, one side) }. Vessel frame.
func model_rudders() -> Array:
	return _model_rudders

func _find_rudders() -> void:
	_model_rudders.clear()
	for node in _visual_template.find_children("*", "Node3D", true, false):
		if rudder_number(node.name) == 0: continue
		var xf := model_to_vessel * _model_transform(node)
		var tris := _collect_triangles("propeller", node)
		var at := xf.origin
		if absf(at.x) < 0.01: at.x = 0.0 # on the centreline
		_model_rudders.append({ "node": String(node.name), "position": at, "axis": _upright(xf), "area": _side_area(tris) })
	_model_rudders.sort_custom(func(a, b): return rudder_number(a.node) < rudder_number(b.node))

# Area seen from the side (m^2) of model-frame triangles, below `top` (vessel frame): half of what
# both faces show.
func _side_area(tris : PackedVector3Array, top := INF) -> float:
	var area := 0.0
	for i in range(0, tris.size() - 2, 3):
		var a := model_to_vessel * tris[i]
		var b := model_to_vessel * tris[i + 1]
		var c := model_to_vessel * tris[i + 2]
		if (a.y + b.y + c.y) / 3.0 < top: area += 0.25 * absf((b - a).cross(c - a).x)
	return area

# The object's own axis nearest upright, pointing up.
static func _upright(xf : Transform3D) -> Vector3:
	var axis := Vector3.ZERO
	for k in 3:
		var a : Vector3 = xf.basis[k].normalized()
		if absf(a.y) > absf(axis.y): axis = a
	return axis if axis.y > 0.0 else -axis

## [propulsion.*] sections of type "propeller" (the default).
func _propellers() -> PackedStringArray:
	return _sections(["propeller"])

## Windage above the design waterline, measured from the rendered model: lateral and frontal
## projected areas (m^2, 0.5 m grid) and the centre of the lateral area (vessel frame).
## [wind] lateral_area / frontal_area / centre in dynamics.cfg override it.
func windage() -> Dictionary:
	if not _windage.is_empty(): return _windage
	var tris := visual_triangles()
	var wl : float = loading.get("draft", 0.0)
	var cell := 0.5
	var side := {}
	var front := {}
	for i in range(0, tris.size() - 2, 3):
		var a := tris[i]
		var b := tris[i + 1]
		var c := tris[i + 2]
		_rasterise(Vector2(a.z, a.y), Vector2(b.z, b.y), Vector2(c.z, c.y), cell, wl, side)
		_rasterise(Vector2(a.x, a.y), Vector2(b.x, b.y), Vector2(c.x, c.y), cell, wl, front)
	var centre := Vector2.ZERO
	for k in side: centre += Vector2(k)
	if not side.is_empty(): centre = (centre / side.size() + Vector2(0.5, 0.5)) * cell
	_windage = { "lateral": side.size() * cell * cell, "frontal": front.size() * cell * cell, "centre": Vector3(0.0, centre.y, centre.x) }
	if dynamics_cfg.has_section("wind"):
		_windage.lateral = float(dynamics_cfg.get_value("wind", "lateral_area", _windage.lateral))
		_windage.frontal = float(dynamics_cfg.get_value("wind", "frontal_area", _windage.frontal))
		_windage.centre = dynamics_cfg.get_value("wind", "centre", _windage.centre)
	return _windage

# Marks grid cells (above `floor`) whose centres lie inside the 2D triangle.
static func _rasterise(a : Vector2, b : Vector2, c : Vector2, cell : float, floor_y : float, out : Dictionary) -> void:
	var lo := Vector2(minf(a.x, minf(b.x, c.x)), maxf(floor_y, minf(a.y, minf(b.y, c.y))))
	var hi := Vector2(maxf(a.x, maxf(b.x, c.x)), maxf(a.y, maxf(b.y, c.y)))
	if hi.y <= floor_y: return
	var d := (b - a).cross(c - a)
	if absf(d) < 1e-9: return
	for j in range(floori(lo.y / cell), floori(hi.y / cell) + 1):
		for i in range(floori(lo.x / cell), floori(hi.x / cell) + 1):
			var p := (Vector2(i, j) + Vector2(0.5, 0.5)) * cell
			if p.y < floor_y: continue
			var w0 := (b - p).cross(c - p) / d
			var w1 := (c - p).cross(a - p) / d
			if w0 >= 0.0 and w1 >= 0.0 and w0 + w1 <= 1.0: out[Vector2i(i, j)] = true

## SimWorld.add_body_thruster() settings for each [propulsion.*] of type "tunnel" (bow/stern
## thruster) or "azimuth" (pod, Z-drive): position (vessel frame), max_thrust in kN, rate,
## turn_rate (deg/s). Outboard motors are azimuths that full helm turns less far (max_angle), from
## the model or, if it has none, from sections of type "outboard".
func thruster_settings() -> Array:
	var out := []
	for section in _sections(["tunnel", "azimuth"]):
		var t := { "type": String(dynamics_cfg.get_value(section, "type")), "name": section.trim_prefix("propulsion.") }
		t.position = dynamics_cfg.get_value(section, "position", Vector3.ZERO)
		t.max_thrust = float(dynamics_cfg.get_value(section, "max_thrust", 30.0)) * 1000.0
		_add_rates(t, section)
		out.append(t)
	var sections := _sections(["outboard"])
	var count := _model_outboards.size() if not _model_outboards.is_empty() else sections.size()
	for i in count:
		# The model says where they are; then the first section's settings count for all of them.
		var section := "" if sections.is_empty() else sections[0 if not _model_outboards.is_empty() else i]
		var t := { "type": "azimuth", "name": "outboard%d" % (i + 1), "outboard": true, "helm_angle_deg": 30.0, "turn_rate_deg": 20.0, "rate": 0.5 }
		t.position = _model_outboards[i].position if not _model_outboards.is_empty() else dynamics_cfg.get_value(section, "position", Vector3.ZERO)
		if section != "":
			t.helm_angle_deg = clampf(float(dynamics_cfg.get_value(section, "max_angle", 30.0)), 1.0, 90.0)
			_add_rates(t, section)
		if section != "" and dynamics_cfg.has_section_key(section, "max_thrust"):
			t.max_thrust = float(dynamics_cfg.get_value(section, "max_thrust")) * 1000.0
		else: t.outboard_share = 1.0 / count
		out.append(t)
	return out

func _add_rates(t : Dictionary, section : String) -> void:
	if dynamics_cfg.has_section_key(section, "rate"): t.rate = float(dynamics_cfg.get_value(section, "rate"))
	if dynamics_cfg.has_section_key(section, "turn_rate"): t.turn_rate_deg = float(dynamics_cfg.get_value(section, "turn_rate"))

## SimWorld.enable_body_propulsion() settings from [propulsion.*], [rudder.*], [manoeuvring].
func propulsion_settings() -> Dictionary:
	var s := {draft = loading.draft}
	var props := _propellers()
	var prop : String = props[0] if not props.is_empty() else ""
	var placed := shafts()
	if not placed.is_empty():
		s.shafts = placed
		var widest := 0.0
		for p in placed: widest = maxf(widest, p.get("diameter", 0.0))
		if widest > 0.0: s.prop_diameter = widest
		if _uses_model_propellers(): s.match_rpm = true # if max_rpm isn't given
	if prop == "" and placed.is_empty(): s.no_main_screw = true # thrusters only (pods): the hull's forces, no main screw
	if prop != "":
		if dynamics_cfg.has_section_key(prop, "diameter"):
			s.prop_diameter = float(dynamics_cfg.get_value(prop, "diameter"))
			for p in placed: p.erase("diameter") # the file's counts for all of them
		if dynamics_cfg.has_section_key(prop, "max_rpm"): s.max_rpm = float(dynamics_cfg.get_value(prop, "max_rpm"))
		if dynamics_cfg.has_section_key(prop, "rpm_rate"): s.rpm_rate = float(dynamics_cfg.get_value(prop, "rpm_rate"))
	if not _model_rudders.is_empty():
		var measured := 0.0
		for r in _model_rudders: measured += r.area
		if measured > 0.0: s.rudder_area = measured
		s.rudders = _model_rudders.map(func(r): return { "position": r.position, "area": r.area if measured > 0.0 else 1.0 })
	var rudder := _first_section("rudder")
	if rudder != "":
		if dynamics_cfg.has_section_key(rudder, "area"): s.rudder_area = float(dynamics_cfg.get_value(rudder, "area"))
		if dynamics_cfg.has_section_key(rudder, "max_angle"): s.max_rudder_deg = float(dynamics_cfg.get_value(rudder, "max_angle"))
		if dynamics_cfg.has_section_key(rudder, "rate"): s.rudder_rate_deg = float(dynamics_cfg.get_value(rudder, "rate"))
	if _steers_by_outboards(): # their legs are her rudder: they turn as one with the motors
		var t : Dictionary = thruster_settings().filter(func(u): return u.has("outboard"))[0]
		var legs := 0.0
		for o in _model_outboards: legs += o.area
		s.rudder_area = legs if legs > 0.0 else 0.06 * hull.length * loading.draft
		s.skeg = 0.06 # of length x draft: a boat this shape doesn't keep straight without one
		s.max_rudder_deg = t.helm_angle_deg
		s.rudder_rate_deg = t.turn_rate_deg
	if dynamics_cfg.has_section("manoeuvring"):
		var c := {}
		for key in dynamics_cfg.get_section_keys("manoeuvring"):
			c[key] = float(dynamics_cfg.get_value("manoeuvring", key))
		s.coefficients = c
	return s

func _first_section(prefix : String) -> String:
	for section in dynamics_cfg.get_sections():
		if section == prefix or section.begins_with(prefix + "."):
			return section
	return ""

## The visual model in the vessel frame (place it at sim.get_body_transform(id)). Physics hull
## and walk collision nodes are removed, so they are never rendered.
func instantiate_visual() -> Node3D:
	var root := Node3D.new()
	root.name = id.validate_node_name()
	var model := _visual_template.duplicate()
	for node in model.find_children("*", "MeshInstance3D", true, false):
		if not is_hidden_node(node.name): continue
		if node.get_child_count() == 0:
			node.get_parent().remove_child(node)
			node.free()
		else:
			(node as MeshInstance3D).mesh = null # keep visual children parented under it
	model.transform = model_to_vessel
	root.add_child(model)
	return root

## A viewpoint in the vessel frame (camera looks along its -Z), e.g. "camera_bridge": the
## model's node of that name (docs/VESSELS.md), else `[views] <name>=Vector3(...)` in
## vessel.cfg (facing the bow), else for the bridge a guess (centreline, 3/4 of the model's
## height, a quarter length aft, where most bridges are). `source`: "node", "cfg" or "guess".
func viewpoint(node_name := BRIDGE_NODE) -> Dictionary:
	var node := _find_empty(node_name)
	if node != null:
		var xf := model_to_vessel * _model_transform(node)
		return { "transform": Transform3D(xf.basis.orthonormalized(), xf.origin), "found": true, "source": "node" }
	if vessel_cfg.has_section_key("views", node_name):
		return { "transform": Transform3D(Basis.IDENTITY, vessel_cfg.get_value("views", node_name)), "found": true, "source": "cfg" }
	var box := _visual_bounds()
	var eye := Vector3(box.get_center().x, box.position.y + 0.75 * box.size.y, box.get_center().z + 0.25 * box.size.z)
	return { "transform": Transform3D(Basis.IDENTITY, eye), "found": false, "source": "guess" }

## Where people on foot start (vessel frame; they drop to the floor below it) and the way they
## face (yaw about +Y, 0 = bow): `spawn_crew` (node or [views] cfg key), else the bridge
## viewpoint, so you start at the helm.
func crew_spawn() -> Dictionary:
	var v := viewpoint(CREW_SPAWN_NODE)
	var at := "spawn_crew"
	if v.source == "guess":
		v = viewpoint(BRIDGE_NODE)
		at = "bridge"
	var xf : Transform3D = v.transform
	var fwd := -xf.basis.z
	return { "position": xf.origin, "yaw": atan2(-fwd.x, -fwd.z), "source": v.source, "at": at }

## What people on board walk on, vessel frame: walk_collision meshes, else every rendered
## triangle.
func walk_triangles() -> PackedVector3Array:
	var tris := _collect_triangles("walk")
	if tris.is_empty(): return visual_triangles()
	for i in tris.size(): tris[i] = model_to_vessel * tris[i]
	return tris

## Every rendered triangle in the vessel frame.
func visual_triangles() -> PackedVector3Array:
	var tris := _collect_triangles("visual")
	for i in tris.size(): tris[i] = model_to_vessel * tris[i]
	return tris

func _find_empty(node_name : String) -> Node3D:
	for node in _visual_template.find_children("*", "Node3D", true, false):
		if String(node.name).to_lower() == node_name: return node
	return null

func _visual_bounds() -> AABB:
	var tris := visual_triangles()
	if tris.is_empty(): return AABB()
	var box := AABB(tris[0], Vector3.ZERO)
	for v in tris: box = box.expand(v)
	return box

## Plain-language summary for the checker.
func report() -> String:
	var lines : PackedStringArray = []
	lines.append("%s (%s)%s" % [display_name, id, "" if version.is_empty() else " v" + version])
	lines.append("  folder:        %s" % folder())
	lines.append("  model:         %s" % visual_file.get_file())
	if errors.is_empty() or not hull.is_empty():
		if not hull.is_empty() and hull.ok:
			var info := SimWorld.get_hull_info(hull.vertices, hull.indices)
			lines.append("  physics hull:  %s; %d triangles, closed: %s" % [hull_source, info.triangles, "yes" if info.closure_error < 1e-6 else "NO"])
			lines.append("  dimensions:    L %.1f m, B %.1f m, D %.1f m (keel to deck)%s" % [hull.length, hull.beam, hull.depth,
					", model height %.1f m" % hull.model_height if hull.lofted else ""])
			lines.append("  bow:           model %s axis%s" % [hull.bow, " (guessed)" if hull.bow_guessed else ""])
		if not loading.is_empty():
			lines.append("  loading:       draft %.2f m, displacement %.0f t, KG %.2f m, GM %.2f m, roll period %.1f s" % [
					loading.draft, loading.mass / 1000.0, loading.centre_of_gravity.y, loading.gm, loading.roll_period])
		if not estimated.is_empty():
			lines.append("  estimated:     %s (write dynamics.cfg to set them)" % ", ".join(estimated))
	if not hull.is_empty():
		var kinds : PackedStringArray = []
		var placed := shafts()
		if _uses_model_propellers():
			kinds.append("%d propeller%s from the model" % [placed.size(), "" if placed.size() == 1 else "s"])
		elif not placed.is_empty(): kinds.append("%d propellers" % placed.size())
		elif not _propellers().is_empty(): kinds.append("single screw")
		for t in thruster_settings():
			if t.has("outboard"):
				kinds.append("%s %s, turns %.0f degrees" % [t.name, "%.1f kN" % (t.max_thrust / 1000.0) if t.has("max_thrust") else "(thrust estimated)", t.helm_angle_deg])
			else: kinds.append("%s %s %.0f kN" % [t.name, "thruster" if t.type == "tunnel" else "pod", t.max_thrust / 1000.0])
		lines.append("  propulsion:    %s" % (", ".join(kinds) if not kinds.is_empty() else ("none, but a rudder" if has_rudder() else "none (drifts)")))
		for p in _model_props:
			var x : float = p.position.x
			lines.append("    %-12s %s, %s, %s" % [p.node + ":", "%.1f m to %s" % [absf(x), "port" if x < 0.0 else "starboard"] if x != 0.0 else "centreline",
					"%.1f m across" % p.diameter if p.diameter > 0.0 else "no mesh",
					("on %s" % _model_outboards[p.outboard].node) if p.outboard >= 0 else "drawn only (the pods drive her)" if p.shaft < 0 else "turns %s going ahead, seen from astern" % ("clockwise" if p.turn > 0 else "anticlockwise")])
		for r in _model_rudders:
			lines.append("    %-12s %s, %s" % [r.node + ":", "%.1f m to %s" % [absf(r.position.x), "port" if r.position.x < 0.0 else "starboard"] if r.position.x != 0.0 else "centreline",
					"%.1f m2" % r.area if r.area > 0.0 else "no mesh"])
		if _visual_template != null:
			var smoke := smoke_points().map(func(p): return "%s at %.1v" % [p.node, p.position])
			lines.append("  smoke:         %s" % ("none (add an empty named smoke1 where it comes out)" if smoke.is_empty() else ", ".join(smoke)))
			if not smoke.is_empty() and not has_propulsion(): lines.append("                 but no engine to make it: add a [propulsion.*] section")
			var wnd := windage()
			lines.append("  windage:       side %.0f m2, front %.0f m2, centre %.1f m %s of midship, %.1f m above the keel" % [wnd.lateral, wnd.frontal,
					absf(wnd.centre.z), "aft" if wnd.centre.z > 0.0 else "forward", wnd.centre.y])
	if _visual_template != null:
		var bridge := viewpoint(BRIDGE_NODE)
		var spawn := crew_spawn()
		var walk := not _collect_triangles("walk").is_empty()
		lines.append("  bridge view:   %s at %v" % [{"node": "camera_bridge node", "cfg": "[views] camera_bridge", "guess": "guessed (add a camera_bridge empty)"}[bridge.source], bridge.transform.origin])
		var start := ("on the bridge" if spawn.source != "guess" else "below the guessed bridge") if spawn.at == "bridge" \
				else ("at the spawn_crew node" if spawn.source == "node" else "at [views] spawn_crew")
		lines.append("  on foot:       start %s; walk on %s" % [start, "walk_collision meshes" if walk else "the rendered model (add walk_collision meshes to control it)"])
	lines.append("  scripts:       %s" % ("none" if not has_scripts else ("enabled (trusted)" if scripts_trusted else "present, disabled")))
	for w in warnings: lines.append("  WARNING: " + w)
	for e in errors: lines.append("  ERROR: " + e)
	return "\n".join(lines)

## Writes vessel.cfg / dynamics.cfg next to the model if they don't exist yet, filled with
## what was found and estimated, and commented. Never overwrites. Returns the files written.
func write_missing_cfg() -> PackedStringArray:
	var written : PackedStringArray = []
	var dir := folder()
	var model_rel := visual_file.trim_prefix(dir + "/") if visual_file.begins_with(dir + "/") else visual_file.get_file()
	if not FileAccess.file_exists(dir.path_join("vessel.cfg")):
		var t := """; MariSim vessel pack manifest (docs/VESSELS.md). Generated by marisim-vessel; edit freely.
[vessel]
format_version=1
id="%s"            ; unique; reverse-DNS style, e.g. "yourname.harbour_tug"
name="%s"
author=""
license=""            ; required to share the pack, e.g. "CC-BY-4.0"
version="1.0.0"
category=""           ; tug, ferry, cargo, tanker, yacht, workboat, ...

[model]
visual="%s"
scale=1.0             ; model units -> metres
bow_axis="%s"         ; where the bow points in the model: +z is Blender's Front view, or -z, +x, -x%s
; deck_height=%.2f    ; m above the keel where the hull ends (detected)
""" % [id, display_name, model_rel, hull.bow, " (a guess)" if hull.bow_guessed else "", hull.depth]
		if _write(dir.path_join("vessel.cfg"), t): written.append("vessel.cfg")
	if not FileAccess.file_exists(dir.path_join("dynamics.cfg")):
		var g : Vector3 = loading.gyration
		var c : Vector3 = loading.centre_of_gravity
		var t := """; MariSim vessel dynamics (docs/VESSELS.md). Generated by marisim-vessel from the model's
; shape: the values below are ESTIMATES. Replace them with real data where you have it.
; Vessel frame: origin on the keel at mid-length and mid-beam; +Y up, +X starboard, -Z bow.

[hydrostatics]
draft=%.2f            ; m at design load (or give mass= in kg instead)
; mass=%.0f           ; kg (displacement at that draft)
centre_of_gravity=Vector3(%.2f, %.2f, %.2f)   ; m; estimated for GM %.2f m
gyration=Vector3(%.2f, %.2f, %.2f)            ; m about pitch, yaw, roll axes (0.25 L, 0.26 L, 0.38 B)
; gm=%.2f             ; target GM (m) used when centre_of_gravity is omitted

%s
[wake]
; start_width=%.1f    ; m
; spread=%.1f         ; m per sqrt(second)

[effects]             ; near wake and spray (defaults suit most ships)
; prop_diameter=%.1f  ; m (default 0.35 x hull depth)
; spray_threshold=1.2 ; m/s; lower for light, fast boats
""" % [loading.draft, loading.mass, c.x, c.y, c.z, loading.gm, g.x, g.y, g.z, loading.gm, _steering_text(), 0.7 * hull.beam, 0.3 * hull.beam, 0.35 * hull.depth]
		if _write(dir.path_join("dynamics.cfg"), t): written.append("dynamics.cfg")
	return written

# The engine and rudder sections of a new dynamics.cfg. Outboards in the model need no propeller of the
# ship's own, and no rudder unless the model has one.
func _steering_text() -> String:
	var rudder := "\n[rudder.main]\nmax_angle=35          ; degrees\n; area=6.0            ; m^2\n"
	if not _model_outboards.is_empty():
		return """[propulsion.motors]   ; the model's outboards, all of them
type="outboard"
max_angle=30          ; degrees at full helm
; max_thrust=2.0      ; kN each; estimated from the boat's length
""" + ("" if _model_rudders.is_empty() else rudder)
	return """[propulsion.main]     ; its size and speed are estimated from the ship's length; delete it for a ship without an engine
type="propeller"
; diameter=2.4        ; m
; max_rpm=200
""" + rudder

func _write(file : String, text : String) -> bool:
	var f := FileAccess.open(file, FileAccess.WRITE)
	if f == null:
		errors.append("could not write %s" % file)
		return false
	f.store_string(text)
	return true
