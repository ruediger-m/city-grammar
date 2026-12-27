extends Control
## The scale bar of the Plan: a round number of metres, as long as fits.

const STEPS_M: Array[int] = [5, 10, 20, 50, 100, 200, 500, 1000, 2000]
const MARGIN := 8.0

## How many pixels a metre has on the Plan.
var px_per_m := 1.0:
	set(value):
		px_per_m = value
		queue_redraw()


func _draw() -> void:
	var metres := STEPS_M[0]
	for step in STEPS_M:
		if step * px_per_m <= size.x - 2.0 * MARGIN:
			metres = step
	var length := metres * px_per_m
	draw_rect(Rect2(0.0, 0.0, length + 2.0 * MARGIN, size.y), Color(1.0, 1.0, 1.0, 0.85))
	draw_rect(Rect2(MARGIN, size.y - 7.0, length, 2.0), Color("222222"))
	draw_string(
		get_theme_default_font(), Vector2(MARGIN, size.y - 11.0), "%d m" % metres,
		HORIZONTAL_ALIGNMENT_LEFT, -1, 11, Color("222222")
	)
