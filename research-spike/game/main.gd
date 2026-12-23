extends Node3D
# Builds the town with the C++ extension, times a few frames, saves a PNG and quits.
# Options go after "--", for example: -- --count=200 --frames=10 --shadows=off --out=/tmp/town.png

# The picture is drawn here and not in the window: on GitHub's Windows machines the desktop is
# only about 1024 pixels wide and would crop it.
var _stage := SubViewport.new()


func _option(option: String, fallback: String) -> String:
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--" + option + "="):
			return argument.get_slice("=", 1)
	return fallback


func _ready() -> void:
	# Looked up by name, so a missing extension ends the run instead of leaving it hanging.
	if not ClassDB.class_exists("SpikeTown"):
		printerr("SPIKE the C++ extension is not loaded")
		get_tree().quit(2)
		return

	var count := int(_option("count", "200"))
	var frames := int(_option("frames", "10"))
	var out := _option("out", "")

	_stage.size = Vector2i(1280, 720)
	_stage.own_world_3d = true
	_stage.msaa_3d = Viewport.MSAA_4X
	_stage.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_stage)

	var start := Time.get_ticks_usec()
	var town: MeshInstance3D = ClassDB.instantiate("SpikeTown")
	var triangles: int = town.build(count, 7)
	_stage.add_child(town)
	var build_ms := (Time.get_ticks_usec() - start) / 1000.0
	_add_surroundings(town.get_aabb())

	start = Time.get_ticks_usec()
	for i in 3:
		await get_tree().process_frame
	var first_ms := (Time.get_ticks_usec() - start) / 1000.0
	start = Time.get_ticks_usec()
	for i in frames:
		await get_tree().process_frame
	var frame_ms := (Time.get_ticks_usec() - start) / 1000.0 / frames

	var saved := "not asked"
	if out != "":
		if DisplayServer.get_name() != "headless":
			await RenderingServer.frame_post_draw
		var image := _stage.get_texture().get_image()
		if image == null or image.is_empty():
			saved = "no image"
		else:
			saved = error_string(image.save_png(out))

	print("SPIKE ", JSON.stringify({
		"godot": Engine.get_version_info().string,
		"display": DisplayServer.get_name(),
		"method": RenderingServer.get_current_rendering_method(),
		"driver": RenderingServer.get_current_rendering_driver_name(),
		"adapter": RenderingServer.get_video_adapter_name(),
		"api": RenderingServer.get_video_adapter_api_version(),
		"houses": count,
		"triangles": triangles,
		"build_ms": snappedf(build_ms, 0.1),
		"first_3_frames_ms": snappedf(first_ms, 0.1),
		"frame_ms": snappedf(frame_ms, 0.1),
		"started_ms": Time.get_ticks_msec(),
		"saved": saved,
	}))
	get_tree().quit(0 if saved in ["OK", "not asked"] else 3)


func _add_surroundings(bounds: AABB) -> void:
	var centre := bounds.get_center()
	var reach := maxf(bounds.size.x, bounds.size.z)

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2.ONE * reach * 4.0
	var grass := StandardMaterial3D.new()
	grass.albedo_color = Color(0.42, 0.50, 0.33)
	plane.material = grass
	ground.mesh = plane
	ground.position = Vector3(centre.x, 0, centre.z)
	_stage.add_child(ground)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-42, 35, 0)
	sun.shadow_enabled = _option("shadows", "on") == "on"
	sun.directional_shadow_max_distance = reach * 2.0
	_stage.add_child(sun)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = ProceduralSkyMaterial.new()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	environment.ssao_enabled = true
	var world := WorldEnvironment.new()
	world.environment = environment
	_stage.add_child(world)

	var camera := Camera3D.new()
	camera.far = reach * 6.0 + 100.0
	camera.fov = 45
	_stage.add_child(camera)
	camera.look_at_from_position(
			centre + Vector3(0.25, 0.42, 0.85) * reach, Vector3(centre.x, 0, centre.z) , Vector3.UP)
	camera.make_current()
