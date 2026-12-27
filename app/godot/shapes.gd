extends RefCounted
## Turns the areas and buildings of a Layout into meshes, for the Plan and the 3D view.
##
## Here a Layout is a Dictionary, in metres east and north of the Centre:
## - "ground": a list of areas in drawing order, each with its "kind", such as "street", and its
##   "rings", none of which is a hole
## - "buildings": each with its "shape", such as "main_building", its "storeys" and its "ring"
##
## Each ring is a PackedVector2Array and runs anticlockwise, seen with north up.

const GROUND := {
	"field": Color("dfe5c3"), "street": Color("ffffff"), "land": Color("e6ead0"),
	"garden": Color("cfdcb4"), "green": Color("bcd19a"), "court": Color("e2dccb"),
	"plaza": Color("e9e2d2"), "path": Color("f6f2e8"), "water": Color("a9c7d8"),
}
const SHAPES := {
	"main_building": Color("8c3f2f"), "side_wing": Color("cf8a5b"),
	"rear_building": Color("e0b45a"), "amenity": Color("4c5b78"),
}
const WALL := Color("f0e6d2")
const EDGE := Color(0.2, 0.1, 0.06, 0.55)
const STOREY_M := 3.1

## The ground lies in thin layers, each a little above the one drawn before it.
const LAYER_M := 0.04


## The height of a building in metres.
static func height_m(building: Dictionary) -> float:
	return building.storeys * STOREY_M + 1.0


## The rectangle around all buildings, in metres east and north.
static func bounds(layout: Dictionary) -> Rect2:
	var around := Rect2(layout.buildings[0].ring[0], Vector2.ZERO)
	for building: Dictionary in layout.buildings:
		for corner: Vector2 in building.ring:
			around = around.expand(corner)
	return around


## Everything filled in the Plan. Its x runs east and its y north, in metres.
static func plan_mesh(layout: Dictionary) -> ArrayMesh:
	var points := PackedVector2Array()
	var colours := PackedColorArray()
	for area: Dictionary in layout.ground:
		for ring: PackedVector2Array in area.rings:
			_add_filled(ring, GROUND[area.kind], points, colours)
	for building: Dictionary in layout.buildings:
		_add_filled(building.ring, SHAPES[building.shape], points, colours)
	return _mesh_2d(Mesh.PRIMITIVE_TRIANGLES, points, colours)


## The edges of the Footprints, one pixel wide at any zoom.
static func edges_mesh(layout: Dictionary) -> ArrayMesh:
	var points := PackedVector2Array()
	for building: Dictionary in layout.buildings:
		var ring: PackedVector2Array = building.ring
		for i in ring.size():
			points.append(ring[i - 1])
			points.append(ring[i])
	var colours := PackedColorArray()
	colours.resize(points.size())
	colours.fill(EDGE)
	return _mesh_2d(Mesh.PRIMITIVE_LINES, points, colours)


## The ground in 3D. East is x, north is -z, and the top layer lies at a height of 0.
static func ground_mesh(layout: Dictionary) -> ArrayMesh:
	var points := PackedVector3Array()
	var normals := PackedVector3Array()
	var colours := PackedColorArray()
	var up: float = -LAYER_M * layout.ground.size()
	for area: Dictionary in layout.ground:
		up += LAYER_M
		for ring: PackedVector2Array in area.rings:
			_add_level(ring, up, GROUND[area.kind], points, normals, colours)
	return _mesh_3d(points, normals, colours)


## The buildings as plain boxes, each with a flat roof in its colour on the Plan.
static func buildings_mesh(layout: Dictionary) -> ArrayMesh:
	var points := PackedVector3Array()
	var normals := PackedVector3Array()
	var colours := PackedColorArray()
	for building: Dictionary in layout.buildings:
		var ring: PackedVector2Array = building.ring
		var up := height_m(building)
		_add_level(ring, up, SHAPES[building.shape], points, normals, colours)
		for i in ring.size():
			var from := ring[i - 1]
			var to := ring[i]
			var outwards := (to - from).orthogonal().normalized()
			var corners: Array[Vector3] = [
				at(from, 0.0), at(from, up), at(to, up), at(from, 0.0), at(to, up), at(to, 0.0)
			]
			for corner in corners:
				points.append(corner)
				normals.append(at(outwards, 0.0))
				colours.append(WALL)
	return _mesh_3d(points, normals, colours)


## A place on the ground, in metres east and north, as a point in 3D at a height.
static func at(place: Vector2, up: float) -> Vector3:
	return Vector3(place.x, up, -place.y)


## The place on the ground under a point in 3D, in metres east and north.
static func place_of(point: Vector3) -> Vector2:
	return Vector2(point.x, -point.z)


static func _add_filled(
	ring: PackedVector2Array, colour: Color, points: PackedVector2Array, colours: PackedColorArray
) -> void:
	for index in Geometry2D.triangulate_polygon(ring):
		points.append(ring[index])
		colours.append(colour)


static func _add_level(
	ring: PackedVector2Array, up: float, colour: Color,
	points: PackedVector3Array, normals: PackedVector3Array, colours: PackedColorArray
) -> void:
	var corners := Geometry2D.triangulate_polygon(ring)
	for i in range(0, corners.size(), 3):
		var a := ring[corners[i]]
		var b := ring[corners[i + 1]]
		var c := ring[corners[i + 2]]
		# Godot shows the side from which a triangle runs clockwise.
		var clockwise: Array[Vector2] = [a, b, c]
		if (b - a).cross(c - a) > 0.0:
			clockwise = [a, c, b]
		for corner in clockwise:
			points.append(at(corner, up))
			normals.append(Vector3.UP)
			colours.append(colour)


static func _mesh_2d(
	primitive: Mesh.PrimitiveType, points: PackedVector2Array, colours: PackedColorArray
) -> ArrayMesh:
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_COLOR] = colours
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(primitive, arrays)
	return mesh


static func _mesh_3d(
	points: PackedVector3Array, normals: PackedVector3Array, colours: PackedColorArray
) -> ArrayMesh:
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_COLOR] = colours
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh
