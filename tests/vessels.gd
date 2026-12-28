extends Node3D
## Vessel packs end to end (docs/VESSELS.md):
##  - the built-in demo pack (cfg files + a `physics_hull` node in its glb) and a folder that
##    holds nothing but a bare glb (everything estimated) both load and spawn;
##  - the collision hull node is not in the rendered scene;
##  - every rendered surface is drawn from both sides (open hull shells don't look half missing);
##  - estimated cfg files written for the bare pack reload to the same ship;
##  - both ships float upright in the scene's waves, far from the origin.
## Exit code 1 on failure. Run: godot4 --path . res://tests/vessels.tscn

const ORIGIN := [1234567.25, 0.0, -7654321.5]
const FRAMES := 24
const SETTLE_SECONDS := 30.0

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var ships := [] # [pack, body id, visual]
var frame := 0
var ok := true

func _ready() -> void:
	main.should_render_imgui = false
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	var demo := VesselPack.open(ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster"))
	_expect(demo.load_pack(), "demo pack loads", demo.report())
	_expect(not demo.hull.lofted, "demo pack uses its physics_hull node as modelled")

	# A folder holding only a glb, as a user would drop in.
	var bare_dir := OS.get_user_data_dir().path_join("test_packs/bare_coaster")
	for f in ["vessel.cfg", "dynamics.cfg"]: DirAccess.remove_absolute(bare_dir.path_join(f))
	DirAccess.make_dir_recursive_absolute(bare_dir)
	DirAccess.copy_absolute(ProjectSettings.globalize_path("res://tests/data/bare_coaster.glb"), bare_dir.path_join("bare_coaster.glb"))
	var bare := VesselPack.open(bare_dir)
	_expect(bare.load_pack(), "glb-only folder loads", bare.report())
	_expect(bare.hull.lofted and bare.hull.bow == "+x" and not bare.hull.bow_guessed, "bare model: hull lofted, bow found at +x")

	# Estimated cfg round trip: write, reload, same ship.
	bare.write_missing_cfg()
	var again := VesselPack.open(bare_dir)
	_expect(again.load_pack() and again.has_dynamics_cfg and again.estimated.is_empty(), "written cfg files are read back")
	_expect(absf(again.loading.draft - bare.loading.draft) < 0.01 and again.loading.centre_of_gravity.distance_to(bare.loading.centre_of_gravity) < 0.01
			and absf(again.loading.mass - bare.loading.mass) < 0.01 * bare.loading.mass, "cfg round trip reproduces the loading")

	print(demo.report())
	print(bare.report())

	var camera := get_viewport().get_camera_3d()
	var fwd := -camera.global_basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var right := fwd.cross(Vector3.UP)
	var base := Vector3(camera.global_position.x, 0.0, camera.global_position.z) + fwd * 70.0
	for k in 2:
		var pack : VesselPack = [demo, again][k]
		var at := base + right * (k * 2 - 1) * 22.0
		var id := pack.spawn(sim, PackedFloat64Array([ORIGIN[0] + at.x, 0.0, ORIGIN[2] + at.z]), atan2(fwd.x, fwd.z) + PI)
		var visual := pack.instantiate_visual()
		add_child(visual)
		ships.append([pack, id, visual])
		var hidden := visual.find_children("*", "MeshInstance3D", true, false).filter(
				func(n): return VesselPack.is_collision_node(n.name) and n.mesh != null)
		_expect(hidden.is_empty(), "%s: collision hull is not rendered" % pack.id)
		_expect(_one_sided_surfaces(visual) == 0, "%s: every surface is drawn from both sides" % pack.id)

	for i in int(SETTLE_SECONDS / sim.get_fixed_dt()):
		sim.step()
	camera.look_at_from_position(base - fwd * 95.0 + right * 30.0 + Vector3(0, 22, 0), base + Vector3(0, 2, 0))
	_sync()

func _one_sided_surfaces(visual : Node3D) -> int:
	var count := 0
	for mi : MeshInstance3D in visual.find_children("*", "MeshInstance3D", true, false):
		if mi.mesh == null: continue
		for s in mi.mesh.get_surface_count():
			var material := mi.get_active_material(s) as BaseMaterial3D
			if material == null or material.cull_mode != BaseMaterial3D.CULL_DISABLED: count += 1
	return count

func _sync() -> void:
	water.set_wave_time(sim.get_render_time())
	for s in ships:
		s[2].transform = sim.get_body_transform(s[1])

func _process(delta : float) -> void:
	sim.advance(delta)
	_sync()
	frame += 1
	if frame < FRAMES: return
	for s in ships:
		var st := sim.get_body_state(s[1])
		var com : PackedFloat64Array = st.centre_of_mass
		var above : float = com[1] - sim.get_ocean_height(com[0], com[2])
		var expected : float = s[0].loading.centre_of_gravity.y - s[0].loading.draft
		_expect(is_finite(above) and absf(st.heel_deg) < 30.0 and absf(above - expected) < 3.0,
				"%s floats upright (heel %.1f deg, CoG %.2f m above the surface, %.2f at rest)" % [s[0].id, st.heel_deg, above, expected])
	print("vessels: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("vessels: vessel pack checks failed")
	get_tree().quit(0 if ok else 1)

func _expect(condition : bool, label : String, detail := "") -> void:
	print("vessels check %-70s %s" % [label, "ok" if condition else "FAIL"])
	if not condition:
		ok = false
		if not detail.is_empty(): print(detail)
