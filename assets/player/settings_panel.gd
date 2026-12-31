class_name SettingsPanel extends CanvasLayer
## In-game settings (F1): lighting and anti-aliasing (kept in user://settings.cfg), weather
## (sea state preset, wind, wave height, swell, visibility), how fast time runs, the sky (time, date, latitude, air
## clarity, exposure; SkySystem) and, where the scene offers it, a vessel to sail. Graphics and
## weather go out as signals for the scene to apply; the sky is set directly.
##
##   var panel := SettingsPanel.new(); add_child(panel)
##   panel.setup(weather, sky, lighting, aa, vessel_paths, vessel_names, current_vessel)  # vessel_paths may be []
##   panel.lighting_changed.connect(...); panel.weather_changed.connect(...)

signal lighting_changed(level : GraphicsQuality.Level)
signal aa_changed(aa : GraphicsQuality.AA)
signal scale_changed(scale : float) ## 0: automatic
signal weather_changed
signal vessel_chosen(path : String)
signal speed_changed(speed : float) ## of time, for ships, sea and sky; 0: paused

const CONFIG := "user://settings.cfg"
const WEATHER_DELAY := 0.3 ## s after the last slider move before the sea is rebuilt

var weather : Weather
var sky : SkySystem
var _lighting : OptionButton
var _aa : OptionButton
var _aa_note : Label
var _preset : OptionButton
var _sliders := {}
var _values := {}
var _vessels : OptionButton
var _hs : Label
var _vessel_paths : PackedStringArray = []
var _timer := Timer.new()
var _quiet := false # updating controls from code: don't emit

# --- persisted graphics choices ----------------------------------------------------------
static func load_lighting() -> int: ## -1: automatic
	var c := ConfigFile.new()
	c.load(CONFIG)
	return int(c.get_value("graphics", "lighting", -1))

static func load_aa() -> GraphicsQuality.AA:
	var c := ConfigFile.new()
	c.load(CONFIG)
	return int(c.get_value("graphics", "aa", GraphicsQuality.AA.AUTO)) as GraphicsQuality.AA

static func load_scale() -> float: ## 0: automatic
	return float(load_value("graphics", "scale", 0.0))

static func save_value(section : String, key : String, value : Variant) -> void:
	var c := ConfigFile.new()
	c.load(CONFIG)
	c.set_value(section, key, value)
	c.save(CONFIG)

static func load_value(section : String, key : String, default : Variant) -> Variant:
	var c := ConfigFile.new()
	c.load(CONFIG)
	return c.get_value(section, key, default)

# --- UI --------------------------------------------------------------------------------------
func setup(w : Weather, sky_system : SkySystem, lighting : GraphicsQuality.Level, aa : GraphicsQuality.AA, vessel_paths := PackedStringArray(), vessel_names := PackedStringArray(), current_vessel := "", speed := 1.0) -> void:
	weather = w
	sky = sky_system
	_vessel_paths = vessel_paths
	layer = 11
	visible = false
	_timer.one_shot = true
	_timer.wait_time = WEATHER_DELAY
	_timer.timeout.connect(func(): weather_changed.emit())
	add_child(_timer)

	var panel := PanelContainer.new()
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.02, 0.04, 0.06, 0.82)
	style.set_corner_radius_all(6)
	style.set_content_margin_all(16)
	panel.add_theme_stylebox_override("panel", style)
	panel.position = Vector2(24, 56)
	add_child(panel)
	# Scrolls when the window is shorter than the panel.
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(440, minf(760.0, get_viewport().get_visible_rect().size.y - 90.0))
	panel.add_child(scroll)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.add_child(box)
	_title(box, "Settings  (F1 closes)")

	_title(box, "Graphics")
	_lighting = _option(box, "Lighting", ["Low (no GI)", "Medium (SSAO + SSIL)", "High (SDFGI + SSAO + SSIL)"], lighting)
	_lighting.item_selected.connect(func(i):
		save_value("graphics", "lighting", i)
		_update_aa_note()
		if not _quiet: lighting_changed.emit(i as GraphicsQuality.Level))
	_aa = _option(box, "Anti-aliasing", GraphicsQuality.AA_NAMES, aa)
	_aa.item_selected.connect(func(i):
		save_value("graphics", "aa", i)
		_update_aa_note()
		if not _quiet: aa_changed.emit(i as GraphicsQuality.AA))
	var scale_option := _option(box, "3D resolution", GraphicsQuality.SCALE_NAMES, maxi(0, GraphicsQuality.SCALES.find(load_scale())))
	scale_option.item_selected.connect(func(i):
		save_value("graphics", "scale", GraphicsQuality.SCALES[i])
		scale_changed.emit(GraphicsQuality.SCALES[i]))
	_aa_note = Label.new()
	_aa_note.text = "MSAA hides AO and GI in this Godot version: pick SMAA or TAA with Medium/High."
	_aa_note.autowrap_mode = TextServer.AUTOWRAP_WORD
	_aa_note.add_theme_color_override("font_color", Color(1.0, 0.8, 0.45))
	_aa_note.add_theme_font_size_override("font_size", 13)
	box.add_child(_aa_note)
	_update_aa_note()

	_title(box, "Weather")
	var names : Array = Weather.PRESETS.map(func(p): return p.name)
	names.append("Custom")
	_preset = _option(box, "Sea state", names, 0)
	_preset.item_selected.connect(func(i):
		if i < Weather.PRESETS.size():
			weather.set_preset(i)
			_sync_weather_controls()
			_weather_edited())
	_slider(box, "wind", "Wind", 0.0, 30.0, 0.5, func(v): return "%.0f kn" % (v * 3600.0 / 1852.0))
	_slider(box, "wind_from", "Wind from", 0.0, 359.0, 1.0, func(v): return "%03d°" % int(v))
	_slider(box, "gusts", "Gusts", 0.0, 2.0, 0.05, func(v): return "%.2f x" % v)
	_slider(box, "wave", "Wave height", 0.0, 2.5, 0.05, func(v): return "%.2f x" % v)
	_slider(box, "swell", "Swell", 0.0, 2.0, 0.05, func(v): return "%.2f x" % v)
	_slider(box, "visibility", "Visibility", 500.0, 20000.0, 100.0, func(v): return "%.1f km" % (v / 1000.0))
	_hs = Label.new()
	_hs.add_theme_font_size_override("font_size", 13)
	_hs.add_theme_color_override("font_color", Color(0.7, 0.8, 0.9))
	box.add_child(_hs)
	_sync_weather_controls()

	_title(box, "Time")
	var speeds := _option(box, "Speed", SPEED_NAMES, maxi(0, SPEEDS.find(speed)))
	speeds.item_selected.connect(func(i): speed_changed.emit(SPEEDS[i]))

	_sky_section(box)

	if not vessel_paths.is_empty():
		_title(box, "Vessel")
		_vessels = _option(box, "Ship", Array(vessel_names), maxi(0, vessel_paths.find(current_vessel)))
		var b := Button.new()
		b.text = "Sail this ship (restarts at sea)"
		b.pressed.connect(func(): vessel_chosen.emit(_vessel_paths[_vessels.selected]))
		box.add_child(b)

## Show the measured significant wave height (after the scene rebuilt the sea).
func show_wave_height(hs : float) -> void:
	_hs.text = "Significant wave height here: %.1f m" % hs

const MONTHS := ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
const MONTH_START := [1, 32, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335]
const SPEEDS := [0.0, 1.0, 2.0, 5.0, 10.0]
const SPEED_NAMES := ["Paused", "Real time", "2x", "5x", "10x"]

# Sky (SkySystem, the Prague sky model): applied immediately, it re-bakes in the background.
func _sky_section(box : VBoxContainer) -> void:
	_title(box, "Sky")
	if sky == null or not sky.available:
		var l := Label.new()
		l.text = "Fixed panorama: %s" % (sky.error if sky != null else "no sky system")
		l.autowrap_mode = TextServer.AUTOWRAP_WORD
		l.add_theme_font_size_override("font_size", 13)
		l.add_theme_color_override("font_color", Color(1.0, 0.8, 0.45))
		box.add_child(l)
		return
	var model := _option(box, "Sky", ["Physical (Prague sky model)", "Fixed panorama"], 0 if sky.enabled else 1)
	model.item_selected.connect(func(i): sky.set_enabled(i == 0))
	_sky_slider(box, "Local time", 0.0, 24.0, 0.05, sky.current_time(),
			func(v): return "%02d:%02d" % [int(v) % 24, int(fmod(v, 1.0) * 60.0)], func(v): sky.set_time_of_day(v))
	_sky_slider(box, "Date", 1.0, 365.0, 1.0, sky.current_day(), _date_text, func(v): sky.set_day_of_year(int(v)))
	_sky_slider(box, "Year", 1900.0, 2100.0, 1.0, sky.current_year(), func(v): return "%d" % int(v), func(v): sky.set_year(int(v)))
	_sky_slider(box, "Latitude", -80.0, 80.0, 0.5, sky.latitude,
			func(v): return "%.1f° %s" % [absf(v), "N" if v >= 0.0 else "S"], func(v): sky.set_latitude(v))
	_sky_slider(box, "Longitude", -180.0, 180.0, 0.5, sky.longitude,
			func(v): return "%.1f° %s" % [absf(v), "E" if v >= 0.0 else "W"], func(v): sky.set_longitude(v))
	var now := Button.new()
	now.text = "Now (this computer's clock)"
	now.pressed.connect(sky.set_now)
	box.add_child(now)
	_sky_slider(box, "Air clarity", 20.0, 131.8, 0.5, sky.visibility, func(v): return "%.0f km" % v, func(v): sky.visibility = v)
	_sky_slider(box, "Sea albedo", 0.0, 1.0, 0.01, sky.albedo, func(v): return "%.2f" % v, func(v): sky.albedo = v)
	_sky_slider(box, "Exposure", -3.0, 3.0, 0.1, sky.exposure_bias, func(v): return "%+.1f EV" % v, func(v): sky.exposure_bias = v)
	var info := Label.new()
	info.add_theme_font_size_override("font_size", 13)
	info.add_theme_color_override("font_color", Color(0.7, 0.8, 0.9))
	box.add_child(info)
	var show := func():
		var st : Dictionary = sky.state
		if st.is_empty(): return
		var d := sky.local_datetime()
		info.text = "%d %s %d, %s\nSun %s\nMoon %s, %d %% lit" % [d.day, MONTHS[d.month - 1], d.year, sky.clock_text(),
				_body_text(st.sun_elevation, st.sun_azimuth), _body_text(st.moon_elevation, st.moon_azimuth), roundi(100.0 * st.moon_illuminated)]
	sky.baked.connect(show)
	show.call()

static func _body_text(elevation : float, azimuth : float) -> String:
	if elevation < -0.27: return "%.1f° below the horizon" % -elevation
	return "%.1f° up, bearing %03d°" % [elevation, int(azimuth)]

static func _date_text(v : float) -> String:
	var d := int(v)
	var m := 11
	while m > 0 and d < MONTH_START[m]: m -= 1
	return "%d %s" % [d - MONTH_START[m] + 1, MONTHS[m]]

func _sky_slider(parent : Control, label : String, lo : float, hi : float, step : float, value : float, fmt : Callable, apply : Callable) -> void:
	var row := _row(parent, label)
	var s := HSlider.new()
	s.min_value = lo
	s.max_value = hi
	s.step = step
	s.value = value
	s.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	s.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(s)
	var v := Label.new()
	v.custom_minimum_size = Vector2(80, 0)
	v.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	v.text = fmt.call(value)
	row.add_child(v)
	s.value_changed.connect(func(x):
		v.text = fmt.call(x)
		apply.call(x))

func set_lighting(level : GraphicsQuality.Level) -> void:
	_quiet = true
	_lighting.select(level)
	_quiet = false
	save_value("graphics", "lighting", level)
	_update_aa_note()

## Returns true when the event was used (F1).
func handle_input(event : InputEvent) -> bool:
	if event is InputEventKey and event.pressed and not event.echo and event.physical_keycode == KEY_F1:
		visible = not visible
		if visible and Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
			Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
		if not visible:
			var focus := get_viewport().gui_get_focus_owner()
			if focus: focus.release_focus() # so Space/WASD go back to the ship
		return true
	return false

func _update_aa_note() -> void:
	_aa_note.visible = GraphicsQuality.aa_hides_lighting(_lighting.selected as GraphicsQuality.Level, _aa.selected as GraphicsQuality.AA)

func _sync_weather_controls() -> void:
	_quiet = true
	_set_slider("wind", weather.wind_speed)
	_set_slider("wind_from", weather.wind_from)
	_set_slider("gusts", weather.gusts)
	_set_slider("wave", weather.wave_scale)
	_set_slider("swell", weather.swell)
	_set_slider("visibility", weather.visibility)
	var i := weather.preset_index()
	_preset.select(i if i >= 0 else Weather.PRESETS.size())
	_quiet = false

func _weather_edited() -> void:
	if _quiet: return
	var i := weather.preset_index()
	_quiet = true
	_preset.select(i if i >= 0 else Weather.PRESETS.size())
	_quiet = false
	_timer.start()

func _title(parent : Control, text : String) -> void:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", 17)
	l.add_theme_color_override("font_color", Color(0.75, 0.88, 1.0))
	parent.add_child(l)

func _row(parent : Control, label : String) -> HBoxContainer:
	var row := HBoxContainer.new()
	var l := Label.new()
	l.text = label
	l.custom_minimum_size = Vector2(120, 0)
	row.add_child(l)
	parent.add_child(row)
	return row

func _option(parent : Control, label : String, items : Array, selected : int) -> OptionButton:
	var o := OptionButton.new()
	for it in items: o.add_item(String(it))
	o.select(selected)
	o.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_row(parent, label).add_child(o)
	return o

func _slider(parent : Control, key : String, label : String, lo : float, hi : float, step : float, fmt : Callable) -> void:
	var row := _row(parent, label)
	var s := HSlider.new()
	s.min_value = lo
	s.max_value = hi
	s.step = step
	s.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	s.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(s)
	var v := Label.new()
	v.custom_minimum_size = Vector2(70, 0)
	v.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	row.add_child(v)
	_sliders[key] = s
	_values[key] = [v, fmt]
	s.value_changed.connect(func(value):
		v.text = fmt.call(value)
		if _quiet: return
		match key:
			"wind": weather.wind_speed = value
			"wind_from": weather.wind_from = value
			"gusts": weather.gusts = value
			"wave": weather.wave_scale = value
			"swell": weather.swell = value
			"visibility": weather.visibility = value
		_weather_edited())

func _set_slider(key : String, value : float) -> void:
	var s : HSlider = _sliders[key]
	s.value = value
	var lv : Array = _values[key]
	lv[0].text = lv[1].call(value)
