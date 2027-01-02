extends Node
## Saves a picture of the whole window, then quits. After "--" come:
## - the path of the PNG
## - its size, such as 3840x2160
## - how much Windows scales the app, such as 1.5
## - perhaps the title of a Preset to pick, such as "Large town", or a scene to draw instead, which
##   only a test of this check uses
##
## The exit code is 0 only if Direct3D 12 drew the picture, and both the Plan and the 3D view show
## something in it.


func _ready() -> void:
	get_tree().quit(0 if await _save_picture() else 1)


func _save_picture() -> bool:
	var arguments := OS.get_cmdline_user_args()
	if arguments.size() < 3 or arguments.size() > 4:
		push_error("Expected a path, a size and a scale after --, and perhaps a Preset or a scene.")
		return false
	# Without a working driver, Godot can fall back to another one, which draws other colours.
	var driver := RenderingServer.get_current_rendering_driver_name()
	if driver != "d3d12":
		push_error("The driver is %s instead of d3d12." % driver)
		return false

	# Not the window: on GitHub's Windows machines the desktop is too small, and would crop it.
	var window := SubViewport.new()
	var sides := arguments[1].split_floats("x")
	var scaling := arguments[2].to_float()
	window.size = Vector2i(roundi(sides[0]), roundi(sides[1]))
	window.size_2d_override = Vector2i((Vector2(window.size) / scaling).round())
	window.size_2d_override_stretch = true
	window.msaa_2d = ProjectSettings.get_setting("rendering/anti_aliasing/quality/msaa_2d")
	window.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var scene: String = ProjectSettings.get_setting("application/run/main_scene")
	var preset := arguments[3] if arguments.size() == 4 else ""
	if preset.begins_with("res://"):
		scene = preset
		preset = ""
	var shown: Node = load(scene).instantiate()
	window.add_child(shown)
	add_child(window)
	if preset:
		await _settle(shown)
		shown.get_node("%Settings").pick(preset)
	await _settle(shown)
	# Not the frames drawn: the app draws only when something changes, so there may be no more.
	for frame in 10:
		await get_tree().process_frame

	var picture := window.get_texture().get_image()
	var views := get_tree().get_nodes_in_group("views")
	if views.size() != 2:
		push_error("There are %d views instead of 2." % views.size())
		return false
	for view: Control in views:
		var part := Rect2i(
			view.global_position * scaling, view.size * scaling
		).intersection(Rect2i(Vector2i.ZERO, picture.get_size()))
		if _is_blank(picture.get_region(part)):
			push_error("The view %s has only one colour." % view.name)
			return false
	var error := picture.save_png(arguments[0])
	if error != OK:
		push_error("Could not save %s: %s" % [arguments[0], error_string(error)])
		return false
	print("%s drew %s" % [RenderingServer.get_video_adapter_name(), arguments[0]])
	return true


## Waits until the app shows the Settlement it was asked for.
func _settle(shown: Node) -> void:
	while shown.has_method("is_working") and shown.is_working():
		await get_tree().process_frame


func _is_blank(picture: Image) -> bool:
	# Buttons cover the edges of a view, so only its middle counts.
	var margin := picture.get_size() / 4
	var first := picture.get_pixelv(picture.get_size() / 2)
	for y in range(margin.y, picture.get_height() - margin.y, 5):
		for x in range(margin.x, picture.get_width() - margin.x, 5):
			if picture.get_pixel(x, y) != first:
				return false
	return true
