extends Camera3D
## The camera of the 3D view. It looks at a point near the ground, its focus, from a distance.
## Places are in metres east and north of the Centre.

## The camera has moved or turned.
signal moved

const Places := preload("res://places.gd")
const ViewMoves := preload("res://view_moves.gd")
const NEAREST_M := 12.0
const FARTHEST_M := 8000.0
## How far away the camera is at most after a double click, in metres.
const NEAR_M := 320.0
## How steeply the camera looks at a whole Settlement.
const WHOLE_SLOPE := deg_to_rad(38.0)
## How much farther away it stays than it must, so that nothing touches the edge.
const MARGIN := 1.05
const LOWEST_EYE_M := 1.7
const FLATTEST := deg_to_rad(2.0)
const STEEPEST := deg_to_rad(89.0)

var focus := Vector3.ZERO
var distance_m := 1500.0
## The way the camera looks: clockwise from north, and down from the horizon, in radians.
var heading := 0.0
var slope := WHOLE_SLOPE

var _moves: Tween


func _ready() -> void:
	_update()


## Moves so that a point in space stays under the cursor, which went from one point to another.
func move(grabbed_up: float, from: Vector2, to: Vector2) -> void:
	stop()
	var ground := Plane(Vector3.UP, grabbed_up)
	var before: Variant = ground.intersects_ray(position, project_ray_normal(from))
	var after: Variant = ground.intersects_ray(position, project_ray_normal(to))
	if before == null or after == null:
		return
	_shift(before - after)
	_update()


## Turns by two angles in radians: clockwise, and downwards.
func turn(clockwise: float, down: float) -> void:
	stop()
	heading = wrapf(heading + clockwise, 0.0, TAU)
	slope = clampf(slope + down, FLATTEST, STEEPEST)
	_update()


## Changes the distance to a point in space by a factor. The point stays where it is on screen,
## unless it is very far away.
func zoom(factor: float, target: Vector3) -> void:
	stop()
	var wanted := clampf(distance_m * factor, NEAREST_M, FARTHEST_M)
	factor = wanted / distance_m
	_shift((target - focus) * (1.0 - factor))
	distance_m = wanted
	_update()


## Moves to a place, and closer if it is far away.
func go_to(place: Vector2) -> void:
	stop()
	_glide(Places.at(place, 0.0), minf(distance_m, NEAR_M), slope, ViewMoves.GLIDE_S)


## Moves so that all of something is in view, in so many seconds. It goes on looking the same way.
## "farthest" says how far that thing reaches in a direction: the largest dot product of the
## direction, a Vector3, with any of its points.
func show_all(farthest: Callable, seconds: float) -> void:
	stop()
	var picture := get_viewport().get_visible_rect().size
	var tangent := tan(deg_to_rad(fov / 2.0))
	var half := Vector2(tangent * picture.x / picture.y, tangent)
	var looking := Basis.from_euler(Vector3(-WHOLE_SLOPE, -heading, 0.0))
	# With each metre of depth, the view grows by "half" to each side. The point that is farthest
	# out on a side says how far that way, and back, the eye must be at least.
	var right: float = farthest.call(looking.x + looking.z * half.x)
	var left: float = farthest.call(-looking.x + looking.z * half.x)
	var top: float = farthest.call(looking.y + looking.z * half.y)
	var bottom: float = farthest.call(-looking.y + looking.z * half.y)
	var back := maxf((right + left) / 2.0 / half.x, (top + bottom) / 2.0 / half.y) * MARGIN
	var eye := looking * Vector3((right - left) / 2.0, (top - bottom) / 2.0, back)
	var wanted := eye.y / sin(WHOLE_SLOPE)
	_glide(
		eye - looking.z * wanted, clampf(wanted, NEAREST_M, FARTHEST_M), WHOLE_SLOPE, seconds
	)


## Ends a move that go_to or show_all began.
func stop() -> void:
	if _moves:
		_moves.kill()


func _glide(to: Vector3, to_distance_m: float, to_slope: float, seconds: float) -> void:
	if seconds == 0.0:
		focus = to
		distance_m = to_distance_m
		slope = to_slope
		_update()
		return
	_moves = create_tween().set_parallel().set_trans(Tween.TRANS_SINE)
	_moves.tween_property(self, "focus", to, seconds)
	_moves.tween_property(self, "distance_m", to_distance_m, seconds)
	_moves.tween_property(self, "slope", to_slope, seconds)
	_moves.tween_method(func(_share: float) -> void: _update(), 0.0, 1.0, seconds)


## Shifts the focus, but not too far at once: near the horizon a pixel is hundreds of metres long.
func _shift(by: Vector3) -> void:
	focus += by.limit_length(distance_m * 0.25)
	focus = Vector3(focus.x, 0.0, focus.z).limit_length(FARTHEST_M) + Vector3.UP * focus.y


func _update() -> void:
	# Close to the ground the camera would sink into it.
	var lowest := asin(clampf((LOWEST_EYE_M - focus.y) / distance_m, 0.0, 1.0))
	basis = Basis.from_euler(Vector3(-maxf(slope, lowest), -heading, 0.0))
	position = focus + basis.z * distance_m
	near = clampf(distance_m * 0.02, 0.2, 10.0)
	moved.emit()
