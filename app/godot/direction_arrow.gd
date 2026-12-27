extends Control
## The arrow on the Plan that shows which way the 3D view looks.

## Clockwise from north, in radians.
var angle := 0.0:
	set(value):
		angle = value
		queue_redraw()


func _draw() -> void:
	var middle := size / 2.0
	draw_circle(middle, size.x / 2.0, Color(0.137, 0.149, 0.173, 0.85), true, -1.0, true)
	draw_set_transform(middle, angle, Vector2.ONE * size.x / 40.0)
	draw_colored_polygon(
		PackedVector2Array([Vector2(0, -14), Vector2(10, 11), Vector2(0, 6), Vector2(-10, 11)]),
		Color("ffd86b")
	)
