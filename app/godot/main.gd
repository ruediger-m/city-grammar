extends Control
## The app's window: the settings on the left, the Plan and the 3D view side by side, the Sliders
## and the text of a Rule File below them, and a bar at the bottom. Every change of the settings
## makes a new Settlement, and the last one stays in the views until the new one is there.

## The smallest window, before Windows scales it.
const SMALLEST := Vector2i(1024, 600)
## The Preset that the app starts with.
const START := "Small town"
## How long it works before the bar shows how far it is.
const PROGRESS_AFTER_MS := 500

## Since when it has been working without a pause, and when the newest settings came, in
## milliseconds since the app started.
var _working_since := 0
var _asked_at := 0
## The request for the last Preset, until its Settlement or a later one is there. Then both views
## show the whole of it: the Plan at once, and the 3D view as soon as it is ready.
var _preset_number := 0
var _view_whole := false
## The rectangle around the last Settlement that was made.
var _bounds := Rect2()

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
	%Plan.shown.connect(_say_time.bind("Plan"))
	%View3D.shown.connect(_say_time.bind("3D view"))
	%Maker.made.connect(_show_made)
	%Maker.built.connect(_show_built)
	%Maker.failed.connect(_show_mistake)
	%Settings.changed.connect(_make)
	_working_since = Time.get_ticks_msec()
	%Settings.pick(START)


func _process(_delta: float) -> void:
	var far: Dictionary = %Maker.how_far()
	if not far.is_empty():
		%Step.text = far.step
		%Share.value = far.share
	elif not %View3D.is_arriving():
		_working_since = Time.get_ticks_msec()
	%Progress.visible = Time.get_ticks_msec() - _working_since >= PROGRESS_AFTER_MS


func _input(event: InputEvent) -> void:
	# Typing in a number ends with a click anywhere else, also where nothing takes the keyboard.
	var typing := get_viewport().gui_get_focus_owner() as LineEdit
	if typing and event is InputEventMouseButton and event.pressed:
		if not typing.get_global_rect().has_point(event.position):
			typing.release_focus()


func _unhandled_key_input(event: InputEvent) -> void:
	if event.is_action_pressed("ui_cancel"):
		for view in _views:
			view.get_node("Fill").button_pressed = false


## Whether the views don't show the newest settings yet, or can't.
func is_working() -> bool:
	return %Maker.is_working() or %Plan.is_arriving() or %View3D.is_arriving()


func _make(settings: Dictionary, preset: bool) -> void:
	_asked_at = Time.get_ticks_msec()
	# A mistake that is still there comes back at once.
	_clear_mistake()
	var number: int = %Maker.make(settings)
	if preset:
		_preset_number = number


func _show_made(made: Dictionary) -> void:
	_bounds = made.area
	var whole: bool = _preset_number > 0 and made.number >= _preset_number
	if whole:
		_preset_number = 0
		_view_whole = true
	%Plan.show_plan(made, whole)
	var count := 0
	for phase: Dictionary in made.phases:
		count += phase.made
	%Size.text = "%s Main Buildings · seed %d" % [_grouped(count), made.seed]
	var eras: Array = made.phases.map(func(phase: Dictionary) -> String: return phase.era)
	%Rules.show_eras(eras, whole)
	%Settings.show_made(made.phases)


func _show_built(view: Dictionary) -> void:
	%View3D.show_settlement(view, _bounds, _view_whole)
	_view_whole = false


func _show_mistake(mistake: Dictionary) -> void:
	%Message.text = mistake.message
	%Message.tooltip_text = mistake.message
	%Settings.mark(mistake.key_path)


func _clear_mistake() -> void:
	%Message.text = ""
	%Message.tooltip_text = ""
	%Settings.clear_marks()


func _say_time(view: String) -> void:
	print("The %s changed after %d ms." % [view, Time.get_ticks_msec() - _asked_at])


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
