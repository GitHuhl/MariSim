class_name ShipHud extends CanvasLayer
## The ship's controls and readings over the view: a bar along the top (who's driving, speed,
## heading, water under the keel, time, view), the wheel at the bottom left, and the engine
## levers and thrusters at the bottom right. Tab hides and shows all of it.
##
## The controls are built from the ship's propulsion units, so every vessel gets the ones it
## has: a lever per engine or pod, a slider per tunnel thruster, a wheel if it can steer. The
## HUD keeps no orders of its own: it shows the ones in the simulation, whoever gave them, and
## says what the player wants through its signals.
##
##   var hud := ShipHud.new(); add_child(hud)
##   hud.setup(sim.get_body_units(ship), 35.0, true)
##   # every frame:
##   hud.show_state({ "units": sim.get_body_units(ship), "helm": 0.0, "speed": 3.1, ... })

signal helm_ordered(helm : float) ## -1..1, + to starboard
signal unit_ordered(unit : int, order : float) ## -1..1
signal stop_ordered ## everything stopped, helm midships
signal pilot_pressed ## the autopilot on or off

const UNIT := 0.8 ## canvas px per design px (designed at 1440 x 810; the canvas is 1152 x 648)
const PANEL := Color(0.035, 0.07, 0.078, 0.74)
const BAR := Color(0.035, 0.07, 0.078, 0.66)
const INK := Color("dfe7e6")
const TEXT := Color("f2f5f3")
const QUIET := Color("c3d0cf")
const NOW := Color("7fd6ee") ## what the ship is doing, beside what was ordered
const PORT := Color("e2574c")
const STARBOARD := Color("35b27a")
const BOLD := preload("res://assets/fonts/Barlow-SemiBold.ttf")
const REGULAR := preload("res://assets/fonts/Barlow-Medium.ttf")

## Moving one engine lever moves them all.
var linked := true:
	set(value):
		linked = value
		if _link != null: _link.text = "Levers linked" if linked else "Levers separate"

var root := Control.new()
var wheel : HudWheel
var levers := {} ## unit index -> HudLever
var _controls : Array[Control] = [] ## the two panels: hidden while the player walks
var _labels := {}
var _readouts := {} ## unit index -> { order, now }
var _units := []
var _max_deg := 35.0
var _pilot : Button
var _link : Button
var _helm_text : Label

func _init() -> void:
	layer = 10

func _ready() -> void:
	var theme := Theme.new()
	theme.default_font = REGULAR
	theme.default_font_size = _px(16)
	root.theme = theme
	root.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	root.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(root)
	_build_bar()

## units: SimWorld.get_body_units(); max_rudder_deg: the ship's; autopilot: there is one here;
## rudder: she has one even if she has no engine.
func setup(units : Array, max_rudder_deg : float, autopilot := false, rudder := false) -> void:
	_units = units
	_pilot.disabled = not autopilot
	_pilot.mouse_filter = Control.MOUSE_FILTER_STOP if autopilot else Control.MOUSE_FILTER_IGNORE
	for c in _controls: c.queue_free()
	_controls.clear()
	levers.clear()
	_readouts.clear()
	wheel = null
	_link = null
	var main := _of_type(["engine", "pod"])
	if not main.is_empty():
		_max_deg = max_rudder_deg if units[main[0]].type == "engine" else units[main[0]].helm_deg
		_build_wheel("Rudder" if units[main[0]].type == "engine" else "Motors" if units[main[0]].outboard else "Pods")
	elif rudder:
		_max_deg = max_rudder_deg
		_build_wheel("Rudder")
	if not units.is_empty(): _build_levers(main, _of_type(["tunnel"]))

## Returns true when the event was used (Tab).
func handle_input(event : InputEvent) -> bool:
	if event is InputEventKey and event.pressed and not event.echo and event.physical_keycode == KEY_TAB:
		visible = not visible
		return true
	return false

## s: pilot (String), units (SimWorld.get_body_units()), helm (order, -1..1), rudder_deg
## (actual, + starboard), speed (m/s through the water, + ahead), heading_deg (compass), aux
## (anything else worth knowing; empty hides it), time (clock text, empty hides it), "time speed"
## (how fast time runs, empty hides it), view,
## graphics (Strings), controls (false while the player walks the deck).
func show_state(s : Dictionary) -> void:
	if not visible: return
	_pilot.text = s.get("pilot", "")
	var speed : float = s.get("speed", 0.0)
	_labels.Speed.text = "%.1f kn%s" % [absf(speed) * 3600.0 / 1852.0, " astern" if speed < -0.05 else ""]
	_labels.Heading.text = "%03d°" % posmod(roundi(s.get("heading_deg", 0.0)), 360)
	for key in ["Time", "Time speed", "View"]:
		_labels[key].text = s.get(key.to_lower(), "")
		_labels[key].get_parent().visible = not _labels[key].text.is_empty()
	_labels.aux.text = s.get("aux", "")
	_labels.graphics.text = s.get("graphics", "")
	for c in _controls: c.visible = s.get("controls", true)
	var units : Array = s.get("units", [])
	if units.size() != _units.size(): return
	if wheel != null:
		var helm : float = s.get("helm", 0.0)
		var main := _of_type(["engine", "pod"])
		wheel.show_helm(helm, units[main[0]].turned if not main.is_empty() and units[main[0]].type == "pod" else s.get("rudder_deg", 0.0) / _max_deg)
		var deg := roundi(absf(helm) * _max_deg)
		_helm_text.text = "Midships" if deg == 0 else "Order %d° %s" % [deg, _side(helm)]
	for i in levers:
		var u : Dictionary = units[i]
		levers[i].show_order(u.order, u.actual)
		var percent := roundi(absf(u.order) * 100.0)
		if u.type == "tunnel":
			_readouts[i].order.text = "Stop" if percent == 0 else "%d%% %s" % [percent, _side(u.order)]
			continue
		_readouts[i].order.text = "Stop" if percent == 0 else "%d%% %s" % [percent, "ahead" if u.order > 0.0 else "astern"]
		var now := "%d rpm" % roundi(absf(u.rpm)) if u.type == "engine" else "%d%% thrust" % roundi(absf(u.actual) * 100.0)
		_readouts[i].now.text = "now %s%s" % [now, " astern" if u.actual < -0.005 else ""]

# --- building it ---------------------------------------------------------------------------------
static func _px(design : float) -> int:
	return roundi(design * UNIT)

static func _side(v : float) -> String:
	return "stbd" if v > 0.0 else "port"

func _of_type(types : Array) -> Array:
	return range(_units.size()).filter(func(i): return _units[i].type in types)

# "Port engine", "Stbd pod", "Bow thruster"; numbered when two would share a name.
func _unit_name(i : int) -> String:
	var plain := func(u : Dictionary) -> String:
		if u.type == "tunnel": return "Bow thruster" if u.at_bow else "Stern thruster"
		return ["Port %s", "%s", "Stbd %s"][int(u.side) + 1] % ("motor" if u.get("outboard", false) else u.type)
	var text : String = plain.call(_units[i])
	var same := range(_units.size()).filter(func(j): return plain.call(_units[j]) == text)
	text = text[0].to_upper() + text.substr(1)
	return text if same.size() == 1 else "%s %d" % [text, same.find(i) + 1]

func _build_bar() -> void:
	var bar := PanelContainer.new()
	bar.add_theme_stylebox_override("panel", _box(BAR, 0, 24, 8))
	bar.set_anchors_and_offsets_preset(Control.PRESET_TOP_WIDE)
	bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	root.add_child(bar)
	var row := _row(bar, 28)
	_pilot = _button(row, "", pilot_pressed.emit)
	for key in ["Speed", "Heading", "Time", "Time speed", "View"]:
		var pair := _row(row, 8)
		_label(pair, key, 15, QUIET)
		_labels[key] = _label(pair, "", 24 if key in ["Speed", "Heading"] else 19, TEXT, true)
	_labels.aux = _label(row, "", 16, TEXT)
	_labels.aux.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_labels.aux.clip_text = true
	_labels.graphics = _label(row, "", 14, QUIET)
	_button(row, "Hide HUD (Tab)", func(): visible = false)

func _build_wheel(title : String) -> void:
	var box := _panel(Control.PRESET_BOTTOM_LEFT, 332)
	var head := _row(box, 8)
	_label(head, title, 18, TEXT, true).size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_helm_text = _label(head, "", 16, TEXT)
	wheel = HudWheel.new()
	wheel.max_deg = _max_deg
	wheel.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	wheel.ordered.connect(helm_ordered.emit)
	box.add_child(wheel)
	var foot := _row(box, 8)
	_label(foot, "A port, D starboard", 15, QUIET).size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_button(foot, "Midships", helm_ordered.emit.bind(0.0))

func _build_levers(main : Array, tunnels : Array) -> void:
	var box := _panel(Control.PRESET_BOTTOM_RIGHT, 300)
	if not main.is_empty():
		var row := _row(box, 12)
		row.alignment = BoxContainer.ALIGNMENT_CENTER
		for i in main:
			var column := VBoxContainer.new()
			column.add_theme_constant_override("separation", _px(4))
			row.add_child(column)
			_centred(_label(column, _unit_name(i), 18, TEXT, true))
			_add_lever(column, i, false)
			_readouts[i] = { "order": _centred(_label(column, "", 16, TEXT, true)), "now": _centred(_label(column, "", 15, NOW)) }
		var foot := _row(box, 8)
		_label(foot, "W ahead, S astern", 15, QUIET).size_flags_horizontal = Control.SIZE_EXPAND_FILL
		if main.size() > 1:
			_link = _button(foot, "", _toggle_link)
			linked = linked # its text
	for i in tunnels:
		var head := _row(box, 8)
		_label(head, _unit_name(i), 18, TEXT, true).size_flags_horizontal = Control.SIZE_EXPAND_FILL
		_readouts[i] = { "order": _label(head, "", 16, TEXT) }
		_add_lever(box, i, true)
	if not tunnels.is_empty():
		var keys := _row(box, 8)
		# With a stern thruster too, the keys swing the bow: the two push opposite ways.
		var stern := tunnels.any(func(i): return not _units[i].at_bow)
		var texts := ["Z bow to port", "X stop", "C bow to stbd"] if stern else ["Z port", "X stop", "C starboard"]
		for k in 3:
			var l := _label(keys, texts[k], 14, INK)
			l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			l.horizontal_alignment = [HORIZONTAL_ALIGNMENT_LEFT, HORIZONTAL_ALIGNMENT_CENTER, HORIZONTAL_ALIGNMENT_RIGHT][k]
	_button(box, "Stop all (Space)", stop_ordered.emit)

func _add_lever(parent : Control, i : int, across : bool) -> void:
	var lever := HudLever.new(across)
	parent.add_child(lever)
	levers[i] = lever
	lever.ordered.connect(func(order : float):
		if not across and linked:
			for j in _of_type(["engine", "pod"]): unit_ordered.emit(j, order)
		else:
			unit_ordered.emit(i, order))

# Linking brings the levers together where they are on average.
func _toggle_link() -> void:
	linked = not linked
	if not linked: return
	var main := _of_type(["engine", "pod"])
	var sum := 0.0
	for i in main: sum += levers[i].order
	for i in main: unit_ordered.emit(i, snappedf(sum / main.size(), 0.05))

func _panel(corner : Control.LayoutPreset, width : float) -> VBoxContainer:
	var panel := PanelContainer.new()
	var style := _box(PANEL, 14, 16, 14)
	style.set_border_width_all(1)
	style.border_color = Color(INK, 0.22)
	panel.add_theme_stylebox_override("panel", style)
	panel.custom_minimum_size.x = _px(width)
	root.add_child(panel)
	var right := corner == Control.PRESET_BOTTOM_RIGHT
	panel.grow_horizontal = Control.GROW_DIRECTION_BEGIN if right else Control.GROW_DIRECTION_END
	panel.grow_vertical = Control.GROW_DIRECTION_BEGIN
	panel.set_anchors_and_offsets_preset(corner, Control.PRESET_MODE_MINSIZE, _px(24))
	_controls.append(panel)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", _px(8))
	panel.add_child(box)
	return box

static func _row(parent : Control, gap : float) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", _px(gap))
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	parent.add_child(row)
	return row

static func _label(parent : Control, text : String, size : float, color : Color, bold := false) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", _px(size))
	l.add_theme_color_override("font_color", color)
	if bold: l.add_theme_font_override("font", BOLD)
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	parent.add_child(l)
	return l

static func _centred(l : Label) -> Label:
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	return l

# Never takes the keyboard focus: Space and Tab stay the ship's.
static func _button(parent : Control, text : String, pressed : Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.focus_mode = Control.FOCUS_NONE
	b.custom_minimum_size.y = _px(44)
	b.add_theme_font_override("font", BOLD)
	b.add_theme_font_size_override("font_size", _px(15))
	var fill := { "normal": 0.1, "hover": 0.2, "pressed": 0.32, "disabled": 0.0 }
	for state in fill:
		var style := _box(Color(INK, fill[state]), 10, 0 if state == "disabled" else 16, 4)
		if state != "disabled":
			style.set_border_width_all(1)
			style.border_color = Color(INK, 0.4)
		b.add_theme_stylebox_override(state, style)
		b.add_theme_color_override("font_%scolor" % ("" if state == "normal" else state + "_"), TEXT)
	b.pressed.connect(pressed)
	parent.add_child(b)
	return b

static func _box(color : Color, radius : float, margin_x : float, margin_y : float) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = color
	style.set_corner_radius_all(_px(radius))
	style.content_margin_left = _px(margin_x)
	style.content_margin_right = _px(margin_x)
	style.content_margin_top = _px(margin_y)
	style.content_margin_bottom = _px(margin_y)
	return style
