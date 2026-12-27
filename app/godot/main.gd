extends Control
## The app's window: the settings on the left, the Plan and the 3D view side by side, the Sliders
## and the text of a Rule File below them, and a bar at the bottom. It shows a fixed example.

const Example := preload("res://example/example.gd")
## The smallest window, before Windows scales it.
const SMALLEST := Vector2i(1024, 600)

@onready var _views: Array[Control] = [%Plan, %View3D]


func _ready() -> void:
	# Without its extension the app can do nothing, but Godot would show the window all the same.
	if not GDExtensionManager.is_extension_loaded("res://city_grammar.gdextension"):
		push_error("The extension is not loaded. Build it first: AGENTS.md says how.")
		get_tree().quit(1)
		return
	var window := get_window()
	# A picture of the app, for the tests, is taken outside the window and brings its own scale.
	if get_viewport() == window:
		window.dpi_changed.connect(_fit_scale)
		_fit_scale()

	for view in _views:
		view.place_chosen.connect(_go_to)
		view.get_node("Fill").toggled.connect(func(on: bool) -> void: _fill(view if on else null))
	%View3D.turned.connect(%Plan.show_direction)
	var layout := Example.layout()
	for view in _views:
		view.show_layout(layout)
	var made := 0
	for phase in Example.PHASES:
		made += phase.made
	%Size.text = "%s · %s Main Buildings · seed %d" % [Example.NAME, _grouped(made), Example.SEED]


func _unhandled_key_input(event: InputEvent) -> void:
	if event.is_action_pressed("ui_cancel"):
		for view in _views:
			view.get_node("Fill").button_pressed = false


## Brings both views to a place.
func _go_to(place: Vector2) -> void:
	for view in _views:
		view.go_to(place)


## Lets a view fill the window, or shows everything again for null.
func _fill(filling: Control) -> void:
	%Settings.visible = filling == null
	%Rules.visible = filling == null
	for view in _views:
		view.visible = filling == null or view == filling


## Makes everything as large as Windows says for this screen, such as 150 %.
func _fit_scale() -> void:
	var window := get_window()
	var scaling := maxf(1.0, DisplayServer.screen_get_dpi(window.current_screen) / 96.0)
	window.content_scale_factor = scaling
	window.min_size = Vector2i(SMALLEST * scaling)


## A number with a comma between each three digits, such as 12,345.
func _grouped(number: int) -> String:
	var text := str(number)
	for comma in range(text.length() - 3, 0, -3):
		text = text.insert(comma, ",")
	return text
