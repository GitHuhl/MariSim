class_name HudLever extends Control
## A lever that gives one propulsion unit its order: upright for an engine or pod (up is
## ahead), lying across for a tunnel thruster (right is starboard). The white handle is the
## order; on an upright lever the blue bar is what the engine is doing now.

signal ordered(order : float) ## -1..1

const TRAVEL := 96.0 ## design px from stop to full, upright
const END := 13.0 ## design px the handle keeps from a lying lever's ends

var across := false
var order := 0.0
var actual := 0.0
var _grabbed := false

func _init(lying := false) -> void:
	across = lying
	custom_minimum_size = (Vector2(120, 44) if across else Vector2(160, 216)) * ShipHud.UNIT
	focus_mode = Control.FOCUS_NONE
	mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND

func show_order(value : float, now : float) -> void:
	if value == order and now == actual: return
	order = value
	actual = now
	queue_redraw()

func _has_point(p : Vector2) -> bool:
	if across: return Rect2(Vector2.ZERO, size).has_point(p)
	return absf(p.x - 0.5 * size.x) < 38.0 * ShipHud.UNIT and p.y >= 0.0 and p.y <= size.y

func _gui_input(event : InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		_grabbed = event.pressed
		if _grabbed: _order_at(event.position)
		accept_event()
	elif event is InputEventMouseMotion and _grabbed:
		_order_at(event.position)
		accept_event()

func _order_at(p : Vector2) -> void:
	var u := ShipHud.UNIT
	var v : float
	if across:
		v = snappedf((p.x - 0.5 * size.x) / (0.5 * size.x - END * u), 0.25)
	else:
		v = snappedf((0.5 * size.y - p.y) / (TRAVEL * u), 0.05)
		if absf(v) < 0.08: v = 0.0 # a notch at stop
	v = clampf(v, -1.0, 1.0)
	if v == order: return
	order = v
	queue_redraw()
	ordered.emit(v)

func _draw() -> void:
	var u := ShipHud.UNIT
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE * u)
	var s := size / u
	var c := 0.5 * s
	if across:
		_bar(Rect2(END - 5.0, c.y - 6.0, c.x - END + 5.0, 12.0), Color(ShipHud.PORT, 0.75))
		_bar(Rect2(c.x, c.y - 6.0, c.x - END + 5.0, 12.0), Color(ShipHud.STARBOARD, 0.75))
		_handle(Rect2(c.x + order * (c.x - END) - 13.0, c.y - 16.0, 26.0, 32.0))
		return
	_bar(Rect2(c.x - 7.0, 8.0, 14.0, 200.0), Color(ShipHud.INK, 0.2))
	var h := actual * TRAVEL
	draw_rect(Rect2(c.x - 7.0, c.y - maxf(h, 0.0), 14.0, absf(h)), ShipHud.NOW)
	draw_rect(Rect2(c.x - 24.0, c.y - 1.0, 48.0, 2.0), ShipHud.INK)
	_handle(Rect2(c.x - 30.0, c.y - order * TRAVEL - 12.0, 60.0, 24.0))
	var font := get_theme_default_font()
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE) # text at its own size, so it stays sharp
	var size_px := roundi(14.0 * u)
	for t in [["Ahead", 14.0], ["Stop", c.y + 5.0], ["Astern", s.y - 4.0]]:
		draw_string(font, Vector2(0.0, t[1] * u), t[0], HORIZONTAL_ALIGNMENT_LEFT, -1, size_px, ShipHud.INK)

func _bar(r : Rect2, color : Color) -> void:
	_box(r, color, 6)

func _handle(r : Rect2) -> void:
	_box(Rect2(r.position + Vector2(0, 3), r.size), Color("8d9a99"), 6)
	_box(r, Color("f2f5f3"), 6)

func _box(r : Rect2, color : Color, radius : int) -> void:
	var style := StyleBoxFlat.new()
	style.bg_color = color
	style.set_corner_radius_all(radius)
	draw_style_box(style, r)
