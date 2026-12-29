class_name HudWheel extends Control
## The ship's wheel with its rudder scale: drag it round to give a helm order. White on the
## scale is the order, blue is where the rudder (or the pods) is now.

signal ordered(helm : float) ## -1 hard to port .. 1 hard to starboard

const DESIGN := Vector2(300, 270) ## drawn at this size, scaled to the control's
const HUB := Vector2(150, 156)
const SCALE_RADIUS := 137.0
const SCALE_ANGLE := 70.0 ## deg either side of the top at full rudder
const WHEEL_ANGLE := 180.0 ## deg the wheel turns for full helm
const GRAB_RADIUS := 118.0
const WOOD := Color("a9703f")
const WOOD_DARK := Color("6d4425")
const WOOD_MID := Color("8a5a34")

var helm := 0.0
var actual := 0.0 ## -1..1 of full rudder
var max_deg := 35.0
var _grabbed := false
var _last := 0.0

func _init() -> void:
	custom_minimum_size = DESIGN * ShipHud.UNIT
	focus_mode = Control.FOCUS_NONE
	mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND

func show_helm(order : float, now : float) -> void:
	if order == helm and now == actual: return
	helm = order
	actual = now
	queue_redraw()

func _has_point(p : Vector2) -> bool:
	return (p / ShipHud.UNIT).distance_to(HUB) < GRAB_RADIUS

func _gui_input(event : InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		_grabbed = event.pressed
		_last = _angle(event.position)
		accept_event()
	elif event is InputEventMouseMotion and _grabbed:
		var a := _angle(event.position)
		helm = clampf(helm + rad_to_deg(angle_difference(_last, a)) / WHEEL_ANGLE, -1.0, 1.0)
		_last = a
		queue_redraw()
		ordered.emit(helm)
		accept_event()

func _angle(p : Vector2) -> float:
	return (p / ShipHud.UNIT - HUB).angle()

func _draw() -> void:
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE * ShipHud.UNIT)
	var top := -PI * 0.5
	var span := deg_to_rad(SCALE_ANGLE)
	draw_arc(HUB, SCALE_RADIUS, top - span, top, 32, ShipHud.PORT, 5.0, true)
	draw_arc(HUB, SCALE_RADIUS, top, top + span, 32, ShipHud.STARBOARD, 5.0, true)
	for i in range(-3, 4):
		var d := Vector2.UP.rotated(span * i / 3.0)
		draw_line(HUB + d * 131.0, HUB + d * 143.0, ShipHud.INK, 2.0, true)
	_turned(actual * span)
	draw_colored_polygon([Vector2(0, -129), Vector2(-9, -147), Vector2(9, -147)], ShipHud.NOW)
	_turned(helm * span)
	var mark := PackedVector2Array([Vector2(-4, -149), Vector2(4, -149), Vector2(4, -124), Vector2(-4, -124), Vector2(-4, -149), Vector2(4, -149)])
	draw_polyline(mark, Color.WHITE, 2.5, true)
	for k in 8:
		_turned(helm * deg_to_rad(WHEEL_ANGLE) + k * PI / 4.0)
		draw_line(Vector2(0, -20), Vector2(0, -88), WOOD_MID, 7.0, true)
		var handle := Color("f3e6c8") if k == 0 else WOOD # the king spoke: up when midships
		draw_line(Vector2(0, -90), Vector2(0, -112), handle, 12.0, true)
		draw_circle(Vector2(0, -112), 6.0, handle, true, -1.0, true)
	_turned(0.0)
	draw_arc(Vector2.ZERO, 74.0, 0.0, TAU, 72, WOOD_DARK, 17.0, true)
	draw_arc(Vector2.ZERO, 74.0, 0.0, TAU, 72, WOOD, 11.0, true)
	draw_circle(Vector2.ZERO, 22.0, WOOD_MID, true, -1.0, true)
	draw_circle(Vector2.ZERO, 11.0, Color("d9b36a"), true, -1.0, true)

func _turned(angle : float) -> void:
	draw_set_transform(HUB * ShipHud.UNIT, angle, Vector2.ONE * ShipHud.UNIT)
