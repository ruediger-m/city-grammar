extends Control
## The Plan on screen: north is up. The left button moves it, the wheel zooms at the cursor, and a
## double click chooses a place. Places are in metres east and north of the Centre.

## Someone double-clicked this place.
signal place_chosen(place: Vector2)

const Shapes := preload("res://shapes.gd")
const ViewMoves := preload("res://view_moves.gd")
const SMALLEST_M := 40.0
const LARGEST_M := 6000.0
## What the shorter side of the view shows at most after a double click, in metres.
const NEAR_M := 420.0
## The edges of the Footprints appear when a metre has this many pixels.
const EDGES_PX_PER_M := 0.8
const FARTHEST_M := 3000.0

## The place in the middle of the view.
var centre := Vector2.ZERO
## How many metres the shorter side of the view shows.
var across_m := 1100.0

var _moves: Tween
## Whether the left button moves the view. After a double click it doesn't, until pressed again.
var _grabbed := false
## The rectangle around the buildings of the Settlement, in metres east and north.
var _bounds := Rect2(-500.0, -500.0, 1000.0, 1000.0)
## Whether the view shows the whole Settlement, and goes on doing so when its size changes.
var _whole := true

@onready var _drawing: Node2D = $Drawing
@onready var _edges: MeshInstance2D = $Drawing/Edges
@onready var _scale_bar: Control = $ScaleBar


func _ready() -> void:
	resized.connect(_fit)
	$Whole.pressed.connect(show_whole)
	_fit()


## Draws a Layout, as shapes.gd describes it.
func show_layout(layout: Dictionary) -> void:
	$Drawing/Areas.mesh = Shapes.plan_mesh(layout)
	_edges.mesh = Shapes.edges_mesh(layout)
	_bounds = Shapes.bounds(layout)
	_fit()


## Turns the arrow. The angle is the way the 3D view looks, clockwise from north.
func show_direction(angle: float) -> void:
	$Arrow.angle = angle


## Moves to a place, and closer if the view shows more than its surroundings.
func go_to(place: Vector2) -> void:
	_stop()
	_glide(place, minf(across_m, NEAR_M))


## Moves so that the whole Settlement is in view.
func show_whole() -> void:
	_stop()
	_whole = true
	_glide(_bounds.get_center(), _whole_across_m())


## The place under a point of the view.
func place_at(point: Vector2) -> Vector2:
	var offset := (point - size / 2.0) * _metres_per_px()
	return centre + Vector2(offset.x, -offset.y)


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_LEFT:
				_grabbed = not event.double_click
				if event.double_click:
					place_chosen.emit(place_at(event.position))
			MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN:
				_zoom(ViewMoves.zoom_factor(event), event.position)
			_:
				return
		accept_event()
	elif (
		event is InputEventMouseMotion and _grabbed and event.button_mask & MOUSE_BUTTON_MASK_LEFT
	):
		_stop()
		centre += Vector2(-event.relative.x, event.relative.y) * _metres_per_px()
		centre = centre.limit_length(FARTHEST_M)
		_update()
		accept_event()


func _zoom(factor: float, point: Vector2) -> void:
	_stop()
	var place := place_at(point)
	across_m = clampf(across_m * factor, SMALLEST_M, LARGEST_M)
	centre += place - place_at(point)
	_update()


func _glide(to: Vector2, to_across_m: float) -> void:
	_moves = create_tween().set_parallel().set_trans(Tween.TRANS_SINE)
	_moves.tween_property(self, "centre", to, ViewMoves.GLIDE_S)
	_moves.tween_property(self, "across_m", to_across_m, ViewMoves.GLIDE_S)
	_moves.tween_method(func(_share: float) -> void: _update(), 0.0, 1.0, ViewMoves.GLIDE_S)


## Ends a move by itself, because someone moves the view now.
func _stop() -> void:
	_whole = false
	if _moves:
		_moves.kill()


func _whole_across_m() -> float:
	var sides := size.max(Vector2.ONE)
	var metres_per_px := maxf(_bounds.size.x / sides.x, _bounds.size.y / sides.y)
	return metres_per_px * minf(sides.x, sides.y) * 1.12


func _fit() -> void:
	if _whole:
		if _moves:
			_moves.kill()
		centre = _bounds.get_center()
		across_m = _whole_across_m()
	_update()


func _metres_per_px() -> float:
	return across_m / maxf(1.0, minf(size.x, size.y))


func _update() -> void:
	var px_per_m := 1.0 / _metres_per_px()
	_drawing.transform = Transform2D(
		Vector2(px_per_m, 0.0), Vector2(0.0, -px_per_m),
		size / 2.0 + Vector2(-centre.x, centre.y) * px_per_m
	)
	_edges.visible = px_per_m >= EDGES_PX_PER_M
	_scale_bar.px_per_m = px_per_m
