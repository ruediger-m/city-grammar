extends Control
## The 3D view. The left button moves it, the right button turns it, the wheel zooms at the cursor,
## and a double click chooses a place. Places are in metres east and north of the Centre.

## Someone double-clicked this place.
signal place_chosen(place: Vector2)
## The way the view looks now: clockwise from north, in radians.
signal turned(heading: float)
## A new Settlement stands in the view.
signal shown

const Places := preload("res://places.gd")
const ViewMoves := preload("res://view_moves.gd")
const TURN_PER_PX := 0.006
## How long a frame may take to hand meshes to Godot, so that the view goes on moving, in
## microseconds.
const HANDING_US := 5000
const PAINTED := preload("res://painted.tres")
## How far the fields reach beyond the ground of the Settlement, in metres.
const FIELDS_BEYOND_M := 8000.0

## Settlements that haven't been handed over yet, the one that is arriving first.
var _arriving: Array[Dictionary] = []
## What the view shows: for the name of each group its "node" and its "parts".
var _groups := {}
## Whether the left button moves the view. After a double click it doesn't, until pressed again.
var _grabbed := false
## The height of what the left button has grabbed.
var _grabbed_up := 0.0
## The rectangle around the Settlement, in metres east and north.
var _bounds := Rect2(-500.0, -500.0, 1000.0, 1000.0)
## Whether the view shows the whole Settlement, and goes on doing so when its size changes.
var _whole := true

@onready var _viewport: SubViewport = $Viewport
@onready var _camera: Camera3D = $Viewport/Camera


func _ready() -> void:
	$Picture.texture = _viewport.get_texture()
	resized.connect(_fit)
	visibility_changed.connect(_draw_if_visible)
	$Whole.pressed.connect(show_whole)
	_camera.moved.connect(func() -> void: turned.emit(_camera.heading))
	_fit()


## Shows a Settlement in 3D, as SettlementMaker tells it, with the rectangle around it. The view
## stays where it is, or shows the whole Settlement. Only what has changed is handed to Godot, a few
## milliseconds in each frame, and the old Settlement stays until all of the new one is there.
func show_settlement(view: Dictionary, bounds: Rect2, whole: bool) -> void:
	_arriving.append({"view": view, "bounds": bounds, "whole": whole})
	# One after another, because each tells only what has changed since the one before it.
	if _arriving.size() > 1:
		return
	while not _arriving.is_empty():
		await _hand_over(_arriving[0])
		_arriving.pop_front()
		shown.emit()


## Whether a Settlement is still being handed over.
func is_arriving() -> bool:
	return not _arriving.is_empty()


## Moves so that the whole Settlement is in view. The view goes on looking the same way.
func show_whole() -> void:
	_whole = true
	_camera.show_all(_farthest, ViewMoves.GLIDE_S)


func go_to(place: Vector2) -> void:
	_whole = false
	_camera.go_to(place)


## Where the ray through a point of the view first meets a building or the ground, or null.
func hit(point: Vector2) -> Variant:
	var from := _camera.position
	var ray := _camera.project_ray_normal(_to_pixels(point))
	var on_ground: Variant = Plane.PLANE_XZ.intersects_ray(from, ray)
	var nearest := INF if on_ground == null else from.distance_to(on_ground)
	for group: Dictionary in _groups.values():
		for part: MeshPart in group.parts:
			nearest = minf(nearest, part.distance_to(from, ray))
	return null if nearest == INF else from + ray * nearest


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_LEFT:
				var target: Variant = hit(event.position)
				_grabbed = not event.double_click
				_grabbed_up = 0.0 if target == null else target.y
				if event.double_click and target != null:
					place_chosen.emit(Places.place_of(target))
			MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN:
				_zoom(ViewMoves.zoom_factor(event), event.position)
			MOUSE_BUTTON_RIGHT:
				pass
			_:
				return
		accept_event()
	elif event is InputEventMouseMotion:
		if _grabbed and event.button_mask & MOUSE_BUTTON_MASK_LEFT:
			_whole = false
			_camera.move(
				_grabbed_up, _to_pixels(event.position - event.relative), _to_pixels(event.position)
			)
		elif event.button_mask & MOUSE_BUTTON_MASK_RIGHT:
			_whole = false
			_camera.turn(event.relative.x * TURN_PER_PX, event.relative.y * TURN_PER_PX)
		else:
			return
		accept_event()


func _zoom(factor: float, point: Vector2) -> void:
	var target: Variant = hit(point)
	_whole = false
	_camera.zoom(factor, _camera.focus if target == null else target)


func _hand_over(arriving: Dictionary) -> void:
	var fresh := {}
	var until := Time.get_ticks_usec() + HANDING_US
	for group: Dictionary in arriving.view.groups:
		if not group.changed:
			fresh[group.name] = _groups[group.name]
			continue
		var node := Node3D.new()
		node.hide()
		$Viewport/Settlement.add_child(node)
		for part: MeshPart in group.parts:
			if Time.get_ticks_usec() > until:
				await get_tree().process_frame
				until = Time.get_ticks_usec() + HANDING_US
			var mesh := MeshInstance3D.new()
			mesh.mesh = part.take_mesh()
			mesh.position = part.place()
			mesh.material_override = PAINTED
			if group.name == "ground":
				mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			node.add_child(mesh)
		fresh[group.name] = {"node": node, "parts": group.parts}
	for group: String in _groups:
		if not fresh.has(group) or fresh[group].node != _groups[group].node:
			_groups[group].node.queue_free()
	_groups = fresh
	for group: Dictionary in _groups.values():
		group.node.show()
	_show_fields(arriving.view)
	_bounds = arriving.bounds
	if arriving.whole:
		_whole = true
		_fit()


## The fields go on in every direction, round the ground that the library makes and at its height:
## below it they would cover the river.
func _show_fields(view: Dictionary) -> void:
	if view.has("field"):
		$Viewport/Fields/North.material_override.albedo_color = view.field
	var around := AABB()
	for part: MeshPart in _groups.ground.parts:
		around = part.box() if around.size == Vector3.ZERO else around.merge(part.box())
	var all := around.grow(FIELDS_BEYOND_M)
	_show_field($Viewport/Fields/West, around.position.y, all.position, Vector3(
		around.position.x, 0.0, all.end.z
	))
	_show_field($Viewport/Fields/East, around.position.y, Vector3(
		around.end.x, 0.0, all.position.z
	), all.end)
	_show_field($Viewport/Fields/North, around.position.y, Vector3(
		around.position.x, 0.0, all.position.z
	), Vector3(around.end.x, 0.0, around.position.z))
	_show_field($Viewport/Fields/South, around.position.y, Vector3(
		around.position.x, 0.0, around.end.z
	), Vector3(around.end.x, 0.0, all.end.z))


## Stretches a field from one corner to another, at a height.
func _show_field(field: MeshInstance3D, up: float, from: Vector3, to: Vector3) -> void:
	var middle := (from + to) / 2.0
	field.position = Vector3(middle.x, up, middle.z)
	field.scale = Vector3(maxf(to.x - from.x, 0.001), 1.0, maxf(to.z - from.z, 0.001))


## Godot can do this by itself, with UPDATE_WHEN_VISIBLE. But then the view stays black at first,
## because it waits for a frame that shows it, and the app draws only when something changes.
func _draw_if_visible() -> void:
	_viewport.render_target_update_mode = (
		SubViewport.UPDATE_ALWAYS if is_visible_in_tree() else SubViewport.UPDATE_DISABLED
	)


## The 3D picture has all the pixels of the screen, however Windows scales the rest of the app.
func _fit() -> void:
	_viewport.size = Vector2i((size * _scale()).round()).max(Vector2i.ONE)
	if _whole:
		_camera.show_all(_farthest, 0.0)


## How far the Settlement reaches in a direction, as show_all of the camera asks. The ground can go
## on beyond the rectangle, such as along a river, and only what lies within it counts.
func _farthest(way: Vector3) -> float:
	var of_bounds := -INF
	for corner: Vector2 in [Vector2(0, 0), Vector2(0, 1), Vector2(1, 0), Vector2(1, 1)]:
		of_bounds = maxf(of_bounds, way.dot(Places.at(_bounds.position + _bounds.size * corner, 0.0)))
	var of_parts := -INF
	for group: String in _groups:
		for part: MeshPart in _groups[group].parts:
			if group == "ground":
				of_parts = maxf(of_parts, part.farthest(way))
			elif group.begins_with("district"):
				of_parts = maxf(of_parts, way.dot(part.box().get_support(way)))
	return of_bounds if of_parts == -INF else minf(of_bounds, of_parts)


func _to_pixels(point: Vector2) -> Vector2:
	return point * _scale()


func _scale() -> Vector2:
	return get_viewport().get_stretch_transform().get_scale()
