extends Node
## Closes the window while the app makes a large town, as someone does with the cross at its top.
## It says when, in seconds since 1970, and CheckClosing.cmake compares that with the end of the
## program. After "--" comes the moment:
## - "making": while the library makes the Settlement
## - "building": when the Plan is ready and the 3D view begins
## - "handing": when the 3D view is ready and goes to Godot, which takes some frames
## - "late": as "making", but it waits before it closes, which the check must notice

## Long enough to be in the middle of the work, which takes several seconds.
const AFTER_S := 0.5
const LATE_MS := 1500


func _ready() -> void:
	var moment := OS.get_cmdline_user_args()[0]
	var main: Control = load("res://main.tscn").instantiate()
	add_child(main)
	while main.is_working():
		await get_tree().process_frame
	main.get_node("%Settings").pick("Large town")
	match moment:
		"building":
			await main.get_node("%Maker").made
		"handing":
			await main.get_node("%Maker").built
		_:
			await get_tree().create_timer(AFTER_S).timeout
	if not main.is_working():
		push_error("The large town was ready before the window closed.")
	print("Closing at %.3f" % Time.get_unix_time_from_system())
	if moment == "late":
		OS.delay_msec(LATE_MS)
	get_window().close_requested.emit()
