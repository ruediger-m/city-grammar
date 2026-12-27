extends Node
## Operates the app with mouse and keyboard events and checks what happens, then quits. The exit
## code is 0 only if every check holds, and each one that doesn't is an error in the output.

const Example := preload("res://example/example.gd")
const Shapes := preload("res://shapes.gd")
const ViewMoves := preload("res://view_moves.gd")
const CHECKS := 30

var _checked := 0
var _failed := false
var _window := SubViewport.new()

@onready var _main: Control = load("res://main.tscn").instantiate()


func _ready() -> void:
	OS.low_processor_usage_mode = false
	_window.size = Vector2i(1280, 720)
	add_child(_window)
	_window.add_child(_main)
	await _frames()
	_check(_sees_all(), "Both views start with the whole Settlement")
	await _check_plan()
	await _check_view_3d()
	await _check_double_click()
	await _check_filling()
	await _check_whole()
	await _check_horizon()
	await _check_borders()
	await _check_phases()
	# An error in a script ends its function without a word to the caller.
	_check(_checked == CHECKS - 1, "Only %d of %d checks ran" % [_checked + 1, CHECKS])
	get_tree().quit(1 if _failed else 0)


func _check_plan() -> void:
	var plan: Control = _main.get_node("%Plan")
	var from := plan.size * Vector2(0.4, 0.6)
	var to := plan.size * Vector2(0.7, 0.3)
	var place: Vector2 = plan.place_at(from)
	await _drag(plan, MOUSE_BUTTON_LEFT, from, to)
	_check(plan.place_at(to).distance_to(place) < 0.1, "The Plan follows the left button")
	var across: float = plan.across_m
	await _wheel(plan, MOUSE_BUTTON_WHEEL_UP, to)
	_check(plan.across_m < across, "The wheel zooms into the Plan")
	_check(plan.place_at(to).distance_to(place) < 0.1, "The Plan zooms at the cursor")
	var centre: Vector2 = plan.centre
	await _drag(plan, MOUSE_BUTTON_RIGHT, from, to)
	_check(plan.centre == centre, "The right button does nothing on the Plan")


func _check_view_3d() -> void:
	var view: Control = _main.get_node("%View3D")
	var camera: Camera3D = view.get_node("Viewport/Camera")
	var from := view.size * Vector2(0.4, 0.7)
	var to := view.size * Vector2(0.6, 0.6)
	var target: Vector3 = view.hit(from)
	await _drag(view, MOUSE_BUTTON_LEFT, from, to)
	_check(view.hit(to).distance_to(target) < 1.0, "The 3D view follows the left button")
	var distance: float = camera.distance_m
	target = view.hit(to)
	await _wheel(view, MOUSE_BUTTON_WHEEL_UP, to)
	_check(camera.distance_m < distance, "The wheel zooms into the 3D view")
	_check(view.hit(to).distance_to(target) < 1.0, "The 3D view zooms at the cursor")
	var focus: Vector3 = camera.focus
	await _drag(view, MOUSE_BUTTON_RIGHT, from, to)
	_check(camera.heading > 0.1, "The right button turns the 3D view")
	_check(camera.focus == focus, "Turning stays at the same place")
	var arrow: Control = _main.get_node("%Plan/Arrow")
	_check(is_equal_approx(arrow.angle, camera.heading), "The arrow shows where the 3D view looks")
	for step in 60:
		await _wheel(view, MOUSE_BUTTON_WHEEL_UP, to)
	_check(camera.distance_m < 20.0 and camera.position.y > 1.0, "The wheel zooms to the street")


func _check_double_click() -> void:
	var plan: Control = _main.get_node("%Plan")
	var view: Control = _main.get_node("%View3D")
	var camera: Camera3D = view.get_node("Viewport/Camera")
	var point := plan.size * Vector2(0.3, 0.4)
	var place: Vector2 = plan.place_at(point)
	await _double_click(plan, point)
	_check(plan.centre.distance_to(place) < 0.1, "A double click on the Plan moves the Plan")
	_check(_seen(camera).distance_to(place) < 0.1, "It moves the 3D view too")
	point = view.size * Vector2(0.6, 0.7)
	var target: Vector3 = view.hit(point)
	await _double_click(view, point)
	place = Shapes.place_of(target)
	_check(plan.centre.distance_to(place) < 0.1, "A double click in 3D moves the Plan")
	_check(_seen(camera).distance_to(place) < 0.1, "It moves the 3D view as well")


func _check_filling() -> void:
	var plan: Control = _main.get_node("%Plan")
	var width := plan.size.x
	var centre: Vector2 = plan.centre
	await _click(plan.get_node("Fill"))
	_check(plan.size.x == 1280.0 and not _main.get_node("%Rules").visible, "The Plan fills the window")
	var escape := InputEventKey.new()
	escape.keycode = KEY_ESCAPE
	escape.pressed = true
	_window.push_input(escape, true)
	await _frames()
	_check(plan.size.x == width and _main.get_node("%View3D").visible, "Escape brings all back")
	_check(plan.centre == centre, "Filling the window doesn't move the Plan")


func _check_whole() -> void:
	var view: Control = _main.get_node("%View3D")
	var heading: float = view.get_node("Viewport/Camera").heading
	_check(not _sees_all(), "After the double click, the views show only a part")
	await _click(_main.get_node("%Plan/Whole"))
	await _click(view.get_node("Whole"))
	await _glided()
	_check(_sees_all(), "The buttons bring back the whole Settlement")
	_check(view.get_node("Viewport/Camera").heading == heading, "The 3D view looks the same way")


func _check_horizon() -> void:
	var view: Control = _main.get_node("%View3D")
	var camera: Camera3D = view.get_node("Viewport/Camera")
	var middle := view.size / 2.0
	await _drag(view, MOUSE_BUTTON_RIGHT, middle, middle + Vector2.UP * 90.0)
	var point := Vector2(middle.x, 0.0)
	while view.hit(point) == null:
		point.y += 1.0
	var focus: Vector3 = camera.focus
	var distance: float = camera.distance_m
	await _wheel(view, MOUSE_BUTTON_WHEEL_UP, point)
	_check(camera.focus.distance_to(focus) < distance, "The wheel near the horizon doesn't jump away")


func _check_borders() -> void:
	var plan: Control = _main.get_node("%Plan")
	await _check_border(_main.get_node("%Settings"), Vector2.RIGHT, "of the settings")
	await _check_border(plan, Vector2.RIGHT, "between the Plan and the 3D view")
	await _check_border(plan.get_parent(), Vector2.DOWN, "below the views")
	await _check_border(_main.get_node("%Rules/Parts/SliderScroll"), Vector2.RIGHT, "of the Sliders")


## Drags the border on the right of a part, or below it, and checks that the part grows by as much.
func _check_border(part: Control, way: Vector2, which: String) -> void:
	var length := part.size.dot(way)
	var border := part.size * (Vector2.ONE - way) / 2.0 + way * (length + 3.0)
	await _drag(part, MOUSE_BUTTON_LEFT, border, border + way * 40.0)
	_check(absf(part.size.dot(way) - length - 40.0) < 2.0, "The border %s can be dragged" % which)


func _check_phases() -> void:
	var list: Control = _main.get_node("%Settings").get_node("%Phases")
	var add: Button = _main.get_node("%Settings").get_node("%AddPhase")
	await _click(add)
	_check(_eras(list) == ["Pre-industrial", "Gründerzeit", "Contemporary"], "A Phase is added")
	await _click(list.get_child(2).get_node("%Up"))
	await _click(list.get_child(0).get_node("%Remove"))
	_check(_eras(list) == ["Contemporary", "Gründerzeit"], "Phases are moved and removed")


func _eras(list: Control) -> Array:
	return list.get_children().map(func(row: Node) -> String: return row.get_node("%Era").text)


## Whether every building is in both views.
func _sees_all() -> bool:
	var plan: Control = _main.get_node("%Plan")
	var camera: Camera3D = _main.get_node("%View3D/Viewport/Camera")
	var shown := Rect2(plan.place_at(Vector2.ZERO), Vector2.ZERO).expand(plan.place_at(plan.size))
	var picture := camera.get_viewport().get_visible_rect()
	for building: Dictionary in Example.layout().buildings:
		for corner: Vector2 in building.ring:
			var point := Shapes.at(corner, 0.0)
			if not shown.has_point(corner) or camera.is_position_behind(point):
				return false
			if not picture.has_point(camera.unproject_position(point)):
				return false
	return true


## The place on the ground that the camera looks at.
func _seen(camera: Camera3D) -> Vector2:
	return Shapes.place_of(camera.focus)


func _check(holds: bool, what: String) -> void:
	_checked += 1
	if not holds:
		_failed = true
		push_error("Doesn't hold: %s." % what)


func _drag(view: Control, button: MouseButton, from: Vector2, to: Vector2) -> void:
	_press(view, button, from, true)
	for step in 10:
		var motion := InputEventMouseMotion.new()
		motion.button_mask = 1 << (button - 1)
		motion.position = view.global_position + from.lerp(to, (step + 1) / 10.0)
		motion.relative = (to - from) / 10.0
		_window.push_input(motion, true)
	_press(view, button, to, false)
	await _frames()


func _wheel(view: Control, button: MouseButton, point: Vector2) -> void:
	_press(view, button, point, true)
	_press(view, button, point, false)
	await get_tree().process_frame


## Like a hand does it: the mouse moves a little before it lets go.
func _double_click(view: Control, point: Vector2) -> void:
	await _click_at(view, point)
	_press(view, MOUSE_BUTTON_LEFT, point, true, true)
	await _frames()
	var motion := InputEventMouseMotion.new()
	motion.button_mask = MOUSE_BUTTON_MASK_LEFT
	motion.position = view.global_position + point + Vector2.RIGHT
	motion.relative = Vector2.RIGHT
	_window.push_input(motion, true)
	_press(view, MOUSE_BUTTON_LEFT, point + Vector2.RIGHT, false)
	await _glided()


func _click(control: Control) -> void:
	await _click_at(control, control.size / 2.0)


func _click_at(control: Control, point: Vector2) -> void:
	_press(control, MOUSE_BUTTON_LEFT, point, true)
	_press(control, MOUSE_BUTTON_LEFT, point, false)
	await _frames()


func _press(
	control: Control, button: MouseButton, point: Vector2, pressed: bool, twice := false
) -> void:
	var event := InputEventMouseButton.new()
	event.button_index = button
	event.button_mask = 1 << (button - 1) if pressed else 0
	event.position = control.global_position + point
	event.pressed = pressed
	event.double_click = twice
	_window.push_input(event, true)


## Waits until both views have got where they were going.
func _glided() -> void:
	await get_tree().create_timer(ViewMoves.GLIDE_S + 0.2).timeout


func _frames() -> void:
	for frame in 3:
		await get_tree().process_frame
