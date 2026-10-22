extends ShipScene
## Open ocean, no harbour: one ship at sea for trials (handling, seakeeping, views, weather).
## Pick the ship in the settings panel (F1 > Vessel: every pack under the vessel search paths,
## see docs/MODDING.md); it restarts at sea with the chosen ship. Weather starts at a moderate
## breeze (Hs ~2 m); change it in F1 > Weather.
##
## Keys (see ShipScene): W/S engine order, A/D helm, Space stop + midships, F5 restart at sea;
## views 1 orbit (right mouse button held), 2 helm, 3 on foot; Tab HUD, G lighting, F1 settings.
## Run: godot4 --path . res://scenes/open_ocean.tscn

const DEFAULT_PACK := "res://vessels/marisim.demo_coaster"
const ORIGIN := [1834567.0, 0.0, -3456789.0] # somewhere offshore; the floating origin keeps it precise
## Where the sky is computed for (Sun, Moon, stars); change in F1 > Sky.
const LATITUDE := 50.0
const LONGITUDE := -20.0

@export var vessel := "" ## pack folder; empty: the last one chosen in the panel, else the demo coaster

func _ready() -> void:
	_begin_world(ORIGIN)
	sky.set_latitude(LATITUDE)
	sky.set_longitude(LONGITUDE)
	weather.set_preset(Weather.MODERATE)
	apply_weather()

	var packs := VesselPack.scan()
	var paths := PackedStringArray()
	var names := PackedStringArray()
	for p in packs:
		paths.append(p.path)
		names.append("%s (%s)" % [p.display_name, p.id])
	var want := vessel if not vessel.is_empty() else String(SettingsPanel.load_value("ocean", "vessel", ""))
	if want.is_empty(): want = ProjectSettings.globalize_path(DEFAULT_PACK)
	pack = VesselPack.open(want)
	if not pack.load_pack():
		push_error("open_ocean: %s; falling back to the demo coaster" % pack.report())
		want = ProjectSettings.globalize_path(DEFAULT_PACK)
		pack = VesselPack.open(want)
		if not pack.load_pack():
			push_error(pack.report())
			return
	ship_id = pack.spawn(sim, PackedFloat64Array([ORIGIN[0], 0.0, ORIGIN[2]]), 0.0) # bow north
	for i in 120: sim.step() # settle in the water
	ship = pack.instantiate_visual()
	add_child(ship)
	_begin_ship(null, paths, names, pack.path)

func _vessel_chosen(path : String) -> void:
	SettingsPanel.save_value("ocean", "vessel", path)
	vessel = path
	get_tree().reload_current_scene()

func _ship_key(event : InputEventKey) -> void:
	if event.physical_keycode == KEY_F5 and not event.echo:
		get_tree().reload_current_scene()
		return
	super(event)
