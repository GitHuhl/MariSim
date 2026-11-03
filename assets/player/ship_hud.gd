class_name ShipHud extends CanvasLayer
## Semi-translucent bar across the top of the screen with the ship's state: who's driving,
## engine order and revolutions, rudder order and angle, speed, heading, view and graphics
## preset. Tab hides/shows it.
##
##   var hud := ShipHud.new(); add_child(hud)
##   # every frame:
##   hud.show_state({ "pilot": "AUTOPILOT: TRANSIT", "engine": 0.5, "helm": 0.0, ... })

const BAR_COLOR := Color(0.02, 0.04, 0.06, 0.55)

var bar := PanelContainer.new()
var _labels := {}

func _ready() -> void:
	layer = 10
	var style := StyleBoxFlat.new()
	style.bg_color = BAR_COLOR
	style.content_margin_left = 16
	style.content_margin_right = 16
	style.content_margin_top = 6
	style.content_margin_bottom = 6
	bar.add_theme_stylebox_override("panel", style)
	bar.set_anchors_and_offsets_preset(Control.PRESET_TOP_WIDE)
	bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(bar)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 28)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	bar.add_child(row)
	for key in ["pilot", "engine", "rudder", "speed", "heading", "aux", "time", "view", "graphics"]:
		var l := Label.new()
		l.add_theme_font_size_override("font_size", 16)
		l.add_theme_color_override("font_color", Color(0.92, 0.95, 0.97))
		l.add_theme_color_override("font_shadow_color", Color(0, 0, 0, 0.6))
		l.mouse_filter = Control.MOUSE_FILTER_IGNORE
		row.add_child(l)
		_labels[key] = l
	var hint := Label.new()
	hint.text = "Tab: hide   F1: settings"
	hint.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	hint.add_theme_font_size_override("font_size", 13)
	hint.add_theme_color_override("font_color", Color(0.7, 0.75, 0.8))
	row.add_child(hint)

## Returns true when the event was used (Tab).
func handle_input(event : InputEvent) -> bool:
	if event is InputEventKey and event.pressed and not event.echo and event.physical_keycode == KEY_TAB:
		visible = not visible
		return true
	return false

## s: pilot (String), engine order (-1..1, or null when the autopilot drives), rpm, max_rpm,
## helm order (-1..1 or null), rudder_deg (actual, + starboard), max_rudder_deg,
## speed (m/s through the water, + ahead), heading_deg (compass), aux (split engines,
## thrusters, under-keel clearance; empty hides it), time (clock text, empty hides it), view,
## graphics (Strings).
func show_state(s : Dictionary) -> void:
	if not visible: return
	_labels.pilot.text = s.get("pilot", "")
	var rpm : float = s.get("rpm", 0.0)
	var order = s.get("engine")
	_labels.engine.text = "ENGINE %s  %d rpm" % [_engine_order(order) if order != null else "auto", roundi(rpm)]
	var helm = s.get("helm")
	var rudder : float = s.get("rudder_deg", 0.0)
	var helm_text := "auto" if helm == null else ("midships" if absf(helm) < 1e-3 else "%d° %s" % [roundi(absf(helm) * s.get("max_rudder_deg", 35.0)), "stbd" if helm > 0.0 else "port"])
	_labels.rudder.text = "RUDDER %s  (%s %d°)" % [helm_text, "stbd" if rudder >= 0.0 else "port", roundi(absf(rudder))]
	var speed : float = s.get("speed", 0.0)
	_labels.speed.text = "SPEED %.1f kn%s" % [absf(speed) * 3600.0 / 1852.0, " astern" if speed < -0.05 else ""]
	_labels.heading.text = "HDG %03d°" % (posmod(roundi(s.get("heading_deg", 0.0)), 360))
	var aux : String = s.get("aux", "")
	_labels.aux.visible = not aux.is_empty()
	_labels.aux.text = aux
	var t : String = s.get("time", "")
	_labels.time.visible = not t.is_empty()
	_labels.time.text = t
	_labels.view.text = "VIEW %s" % s.get("view", "")
	_labels.graphics.text = "GFX %s" % s.get("graphics", "")

static func _engine_order(order : float) -> String:
	if absf(order) < 1e-3: return "STOP"
	return "%d%% %s" % [roundi(absf(order) * 100.0), "ahead" if order > 0.0 else "astern"]
