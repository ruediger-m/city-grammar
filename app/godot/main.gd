extends Node3D
## What the app starts with: an empty 3D view.


func _ready() -> void:
	# Without its extension the app can do nothing, but Godot would show the view all the same.
	if not GDExtensionManager.is_extension_loaded("res://city_grammar.gdextension"):
		push_error("The extension is not loaded. Build it first: AGENTS.md says how.")
		get_tree().quit(1)
