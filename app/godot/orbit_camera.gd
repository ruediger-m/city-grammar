extends Camera3D
## The camera of the 3D view. It looks at a point near the ground, its focus, from a distance.
## Places are in metres east and north of the Centre.

## The camera has moved or turned.
signal moved

const Shapes := preload("res://shapes.gd")
const NEAREST_M := 12.0
const FARTHEST_M := 4000.0
## How far away the camera is at most after a double click, in metres.
const NEAR_M := 320.0
const LOWEST_EYE_M := 1.7
const FLATTEST := deg_to_rad(2.0)
const STEEPEST := deg_to_rad(89.0)

var focus := Vector3.ZERO
var distance_m := 1500.0
## The way the camera looks: clockwise from north, and down from the horizon, in radians.
var heading := 0.0
var slope := deg_to_rad(38.0)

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
	# Near the horizon a pixel is hundreds of metres long.
	focus += (before - after).limit_length(distance_m * 0.25)
	focus = Vector3(focus.x, 0.0, focus.z).limit_length(FARTHEST_M) + Vector3.UP * focus.y
	_update()


## Turns by two angles in radians: clockwise, and downwards.
func turn(clockwise: float, down: float) -> void:
	stop()
	heading = wrapf(heading + clockwise, 0.0, TAU)
	slope = clampf(slope + down, FLATTEST, STEEPEST)
	_update()


## Changes the distance to a point in space by a factor. The point stays where it is on screen.
func zoom(factor: float, target: Vector3) -> void:
	stop()
	var wanted := clampf(distance_m * factor, NEAREST_M, FARTHEST_M)
	factor = wanted / distance_m
	distance_m = wanted
	focus = target + (focus - target) * factor
	_update()


## Moves to a place, and closer if it is far away.
func go_to(place: Vector2) -> void:
	stop()
	_moves = create_tween().set_parallel().set_trans(Tween.TRANS_SINE)
	_moves.tween_property(self, "focus", Shapes.at(place, 0.0), 0.4)
	_moves.tween_property(self, "distance_m", minf(distance_m, NEAR_M), 0.4)
	_moves.tween_method(func(_share: float) -> void: _update(), 0.0, 1.0, 0.4)


## Ends a move that go_to began.
func stop() -> void:
	if _moves:
		_moves.kill()


func _update() -> void:
	# Close to the ground the camera would sink into it.
	var lowest := asin(clampf((LOWEST_EYE_M - focus.y) / distance_m, 0.0, 1.0))
	basis = Basis.from_euler(Vector3(-maxf(slope, lowest), -heading, 0.0))
	position = focus + basis.z * distance_m
	near = clampf(distance_m * 0.02, 0.2, 10.0)
	moved.emit()
