extends Node
## Saves a picture of what the app starts with, then quits. The first argument after "--" is the
## path of the PNG. A second one names another scene to draw instead, which only a test of this
## check uses. The exit code is 0 only if the picture shows something and Direct3D 12 drew it.


func _ready() -> void:
	get_tree().quit(0 if await _save_picture() else 1)


func _save_picture() -> bool:
	var arguments := OS.get_cmdline_user_args()
	if arguments.is_empty() or arguments.size() > 2:
		push_error("Expected the path of the picture after --, and perhaps a scene.")
		return false
	var scene: String = (
		arguments[1] if arguments.size() == 2
		else ProjectSettings.get_setting("application/run/main_scene")
	)
	# Without a working driver, Godot can fall back to another one, which draws other colours.
	var driver := RenderingServer.get_current_rendering_driver_name()
	if driver != "d3d12":
		push_error("The driver is %s instead of d3d12." % driver)
		return false

	# Not the window: on GitHub's Windows machines the desktop is too small, and would crop it.
	var view := SubViewport.new()
	# The size of the window, from project.godot.
	view.size = Vector2i(
		ProjectSettings.get_setting("display/window/size/viewport_width"),
		ProjectSettings.get_setting("display/window/size/viewport_height")
	)
	view.own_world_3d = true
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	view.add_child(load(scene).instantiate())
	add_child(view)
	for frame in 3:
		await RenderingServer.frame_post_draw

	var picture := view.get_texture().get_image()
	if _is_blank(picture):
		push_error("The picture has only one colour.")
		return false
	var error := picture.save_png(arguments[0])
	if error != OK:
		push_error("Could not save %s: %s" % [arguments[0], error_string(error)])
		return false
	print("%s drew %s" % [RenderingServer.get_video_adapter_name(), arguments[0]])
	return true


func _is_blank(picture: Image) -> bool:
	var first := picture.get_pixel(0, 0)
	for y in range(0, picture.get_height(), 10):
		for x in range(0, picture.get_width(), 10):
			if picture.get_pixel(x, y) != first:
				return false
	return true
