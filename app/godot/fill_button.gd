extends Button
## The button on each view that lets it fill the window. Four corners stand for the window.


func _draw() -> void:
	var colour := get_theme_color("font_color")
	var middle := size / 2.0
	# Pressed, the view fills the window, and the corners point inwards.
	var tip := 4.0 if button_pressed else 7.0
	var arm := 4.0 if button_pressed else -4.0
	for corner: Vector2 in [Vector2(-1, -1), Vector2(1, -1), Vector2(1, 1), Vector2(-1, 1)]:
		var at := middle + corner * tip
		draw_line(at, at + Vector2(corner.x * arm, 0.0), colour, 1.5, true)
		draw_line(at, at + Vector2(0.0, corner.y * arm), colour, 1.5, true)
