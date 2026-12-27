extends RefCounted
## How the Plan and the 3D view move alike.

## How long a view takes to get to a place, or to show the whole Settlement.
const GLIDE_S := 0.4
const ZOOM_STEP := 1.15


## The factor by which the wheel changes how much a view shows, or 0 for any other button.
static func zoom_factor(event: InputEventMouseButton) -> float:
	var step := 0.0
	match event.button_index:
		MOUSE_BUTTON_WHEEL_UP:
			step = 1.0 / ZOOM_STEP
		MOUSE_BUTTON_WHEEL_DOWN:
			step = ZOOM_STEP
		_:
			return 0.0
	# A touchpad sends parts of a step.
	return pow(step, event.factor if event.factor > 0.0 else 1.0)
