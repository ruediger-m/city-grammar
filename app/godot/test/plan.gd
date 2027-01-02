extends Node
## Compares the Plan in the app with the library's own picture of the same Settlement, then quits.
## After "--" come the picture, without a scale bar, and the title of the Preset. The exit code is 0
## only if both show the same shapes in the same colours, and if it notices a Plan that is a little
## out of place.

## A pixel differs when red, green or blue is more than this far off, of 255. Without even the
## smallest outbuilding, several pixels would.
const TOLERANCE := 32
## How far off the wrong Plan is, in metres.
const OFF_M := 1.0

var _sheet := SubViewport.new()
var _paper := ColorRect.new()
var _drawing: Node2D
var _area := Rect2()


func _ready() -> void:
	# Otherwise it draws only when something changes, and waiting for a frame may take for ever.
	OS.low_processor_usage_mode = false
	get_tree().quit(0 if await _compare() else 1)


func _compare() -> bool:
	var arguments := OS.get_cmdline_user_args()
	if arguments.size() != 2:
		push_error("Expected a picture and the title of a Preset after --.")
		return false
	var wanted := Image.load_from_file(arguments[0])
	if wanted == null:
		return false
	await _take_plan(arguments[1])
	# Both smooth the edges in ways of their own. At half of this size again, that evens out.
	wanted.convert(Image.FORMAT_RGB8)
	wanted.shrink_x2()
	_sheet.size = wanted.get_size()
	wanted.shrink_x2()
	var wrong := _differing(await _picture(0.0), wanted)
	var wrong_if_off := _differing(await _picture(OFF_M), wanted)
	print("%s: %d pixels differ, and %d when the Plan is %.1f m off." % [
		arguments[1], wrong, wrong_if_off, OFF_M
	])
	if wrong > 0:
		push_error("The Plan of %s is not the library's." % arguments[1])
		return false
	if wrong_if_off == 0:
		push_error("The comparison doesn't notice a Plan that is %.1f m off." % OFF_M)
		return false
	return true


## Lets the app make a Preset and takes the drawing out of its Plan.
func _take_plan(preset: String) -> void:
	var window := SubViewport.new()
	window.size = Vector2i(1280, 720)
	add_child(window)
	var main: Control = load("res://main.tscn").instantiate()
	window.add_child(main)
	main.get_node("%Maker").made.connect(func(made: Dictionary) -> void: _area = made.area)
	main.get_node("%Settings").pick(preset)
	while main.is_working():
		await get_tree().process_frame
	_drawing = main.get_node("%Plan/Drawing")
	_paper.set_anchors_preset(Control.PRESET_FULL_RECT)
	_paper.color = main.get_node("%Plan/Field").color
	_sheet.msaa_2d = ProjectSettings.get_setting("rendering/anti_aliasing/quality/msaa_2d")
	_sheet.add_child(_paper)
	_drawing.reparent(_sheet, false)
	add_child(_sheet)
	main.queue_free()


## The Plan, so many metres out of place to the east.
func _picture(off_m: float) -> Image:
	var px_per_m := maxi(_sheet.size.x, _sheet.size.y) / maxf(_area.size.x, _area.size.y)
	_drawing.transform = Transform2D(
		Vector2(px_per_m, 0.0), Vector2(0.0, -px_per_m),
		Vector2(off_m - _area.position.x, _area.end.y) * px_per_m
	)
	_drawing.material.set_shader_parameter("px_per_m", px_per_m)
	_sheet.render_target_update_mode = SubViewport.UPDATE_ONCE
	for frame in 3:
		await RenderingServer.frame_post_draw
	var picture := _sheet.get_texture().get_image()
	picture.convert(Image.FORMAT_RGB8)
	picture.shrink_x2()
	return picture


## How many pixels differ.
func _differing(one: Image, other: Image) -> int:
	var a := one.get_data()
	var b := other.get_data()
	var count := 0
	for pixel in range(0, a.size(), 3):
		if (
			absi(a[pixel] - b[pixel]) > TOLERANCE
			or absi(a[pixel + 1] - b[pixel + 1]) > TOLERANCE
			or absi(a[pixel + 2] - b[pixel + 2]) > TOLERANCE
		):
			count += 1
	return count
