extends Control
## The 3D view. The left button moves it, the right button turns it, the wheel zooms at the cursor,
## and a double click chooses a place. Places are in metres east and north of the Centre.

## Someone double-clicked this place.
signal place_chosen(place: Vector2)
## The way the view looks now: clockwise from north, in radians.
signal turned(heading: float)

const Shapes := preload("res://shapes.gd")
const ViewMoves := preload("res://view_moves.gd")
const TURN_PER_PX := 0.006

var _buildings: Array = []
## Whether the left button moves the view. After a double click it doesn't, until pressed again.
var _grabbed := false
## The height of what the left button has grabbed.
var _grabbed_up := 0.0
## The rectangle around the buildings of the Settlement, in metres east and north.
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


## Shows a Layout, as shapes.gd describes it.
func show_layout(layout: Dictionary) -> void:
	_buildings = layout.buildings
	$Viewport/Ground.mesh = Shapes.ground_mesh(layout)
	$Viewport/Buildings.mesh = Shapes.buildings_mesh(layout)
	_bounds = Shapes.bounds(layout)
	_fit()


## Moves so that the whole Settlement is in view. The view goes on looking the same way.
func show_whole() -> void:
	_whole = true
	_camera.show_all(_bounds, ViewMoves.GLIDE_S)


func go_to(place: Vector2) -> void:
	_whole = false
	_camera.go_to(place)


## Where the ray through a point of the view first meets a building or the ground, or null.
func hit(point: Vector2) -> Variant:
	var from := _camera.position
	var ray := _camera.project_ray_normal(_to_pixels(point))
	var on_ground: Variant = Plane.PLANE_XZ.intersects_ray(from, ray)
	var nearest := INF if on_ground == null else from.distance_to(on_ground)
	var start := Shapes.place_of(from)
	var along := Shapes.place_of(ray)
	for building: Dictionary in _buildings:
		nearest = minf(nearest, _distance_to(building, start, along, from.y, ray.y))
	return null if nearest == INF else from + ray * nearest


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_LEFT:
				var target: Variant = hit(event.position)
				_grabbed = not event.double_click
				_grabbed_up = 0.0 if target == null else target.y
				if event.double_click and target != null:
					place_chosen.emit(Shapes.place_of(target))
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


## How far along a ray a building is, or INF. The ray is given by its place and way on the ground,
## and its height and rise.
func _distance_to(
	building: Dictionary, start: Vector2, along: Vector2, up: float, rise: float
) -> float:
	var ring: PackedVector2Array = building.ring
	var top := Shapes.height_m(building)
	var nearest := INF
	if rise < 0.0 and up > top:
		var distance := (top - up) / rise
		if Geometry2D.is_point_in_polygon(start + along * distance, ring):
			nearest = distance
	for i in ring.size():
		var side := ring[i] - ring[i - 1]
		var facing := along.cross(side)
		if is_zero_approx(facing):
			continue
		var distance := (ring[i - 1] - start).cross(side) / facing
		var share := (ring[i - 1] - start).cross(along) / facing
		var height := up + rise * distance
		if distance > 0.0 and share >= 0.0 and share <= 1.0 and height >= 0.0 and height <= top:
			nearest = minf(nearest, distance)
	return nearest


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
		_camera.show_all(_bounds, 0.0)


func _to_pixels(point: Vector2) -> Vector2:
	return point * _scale()


func _scale() -> Vector2:
	return get_viewport().get_stretch_transform().get_scale()
