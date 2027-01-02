extends RefCounted
## Places on the ground are in metres east and north of the Centre. In the 3D view, east is x, up is
## y and north is -z.


## A place on the ground as a point in 3D at a height.
static func at(place: Vector2, up: float) -> Vector3:
	return Vector3(place.x, up, -place.y)


## The place on the ground under a point in 3D.
static func place_of(point: Vector3) -> Vector2:
	return Vector2(point.x, -point.z)
