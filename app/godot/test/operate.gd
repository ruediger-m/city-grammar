extends Node
## Operates the app with mouse and keyboard events and checks what happens, then quits. The exit
## code is 0 only if every check holds, and each one that doesn't is an error in the output.

const Places := preload("res://places.gd")
const ViewMoves := preload("res://view_moves.gd")
const CHECKS := 80
## The fewest Presets that the library must make. It can't make those with a river yet.
const FEWEST_PRESETS := 5

var _checked := 0
var _failed := false
var _window := SubViewport.new()

@onready var _main: Control = load("res://main.tscn").instantiate()


func _ready() -> void:
	OS.low_processor_usage_mode = false
	_window.size = Vector2i(1280, 720)
	_window.gui_embed_subwindows = true
	add_child(_window)
	_window.add_child(_main)
	await _settled()
	_check(_preset().text == "Small town", "The app starts with the small town")
	_check(_made_of(0) > 100 and _made_of(1) > 800, "The small town is made at the start")
	_check(_sees_all(), "Both views start with the whole Settlement")
	await _check_plan()
	await _check_view_3d()
	await _check_double_click()
	await _check_filling()
	await _check_whole()
	await _check_horizon()
	await _check_borders()
	await _check_rules()
	await _check_presets()
	await _check_seed()
	await _check_phases()
	await _check_lines()
	await _check_mistakes()
	await _check_changes_while_working()
	# An error in a script ends its function without a word to the caller.
	_check(_checked == CHECKS - 1, "Only %d of %d checks ran" % [_checked + 1, CHECKS])
	get_tree().quit(1 if _failed else 0)


func _check_plan() -> void:
	var plan: Control = _main.get_node("%Plan")
	var from := plan.size * Vector2(0.4, 0.6)
	var to := plan.size * Vector2(0.7, 0.3)
	var place: Vector2 = plan.place_at(from)
	await _drag(plan, MOUSE_BUTTON_LEFT, from, to)
	_check(plan.place_at(to).distance_to(place) < 0.1, "The Plan follows the left button")
	var across: float = plan.across_m
	await _wheel(plan, MOUSE_BUTTON_WHEEL_UP, to)
	_check(plan.across_m < across, "The wheel zooms into the Plan")
	_check(plan.place_at(to).distance_to(place) < 0.1, "The Plan zooms at the cursor")
	var centre: Vector2 = plan.centre
	await _drag(plan, MOUSE_BUTTON_RIGHT, from, to)
	_check(plan.centre == centre, "The right button does nothing on the Plan")


func _check_view_3d() -> void:
	var view: Control = _main.get_node("%View3D")
	var camera: Camera3D = view.get_node("Viewport/Camera")
	var from := view.size * Vector2(0.4, 0.7)
	var to := view.size * Vector2(0.6, 0.6)
	var target: Vector3 = view.hit(from)
	await _drag(view, MOUSE_BUTTON_LEFT, from, to)
	_check(view.hit(to).distance_to(target) < 1.0, "The 3D view follows the left button")
	var distance: float = camera.distance_m
	target = view.hit(to)
	await _wheel(view, MOUSE_BUTTON_WHEEL_UP, to)
	_check(camera.distance_m < distance, "The wheel zooms into the 3D view")
	_check(view.hit(to).distance_to(target) < 1.0, "The 3D view zooms at the cursor")
	var focus: Vector3 = camera.focus
	await _drag(view, MOUSE_BUTTON_RIGHT, from, to)
	_check(camera.heading > 0.1, "The right button turns the 3D view")
	_check(camera.focus == focus, "Turning stays at the same place")
	var arrow: Control = _main.get_node("%Plan/Arrow")
	_check(is_equal_approx(arrow.angle, camera.heading), "The arrow shows where the 3D view looks")
	for step in 60:
		await _wheel(view, MOUSE_BUTTON_WHEEL_UP, to)
	_check(camera.distance_m < 20.0 and camera.position.y > 1.0, "The wheel zooms to the street")


func _check_double_click() -> void:
	var plan: Control = _main.get_node("%Plan")
	var view: Control = _main.get_node("%View3D")
	var camera: Camera3D = view.get_node("Viewport/Camera")
	var point := plan.size * Vector2(0.3, 0.4)
	var place: Vector2 = plan.place_at(point)
	await _double_click(plan, point)
	_check(plan.centre.distance_to(place) < 0.1, "A double click on the Plan moves the Plan")
	_check(_seen(camera).distance_to(place) < 0.1, "It moves the 3D view too")
	point = view.size * Vector2(0.6, 0.7)
	var target: Vector3 = view.hit(point)
	await _double_click(view, point)
	place = Places.place_of(target)
	_check(plan.centre.distance_to(place) < 0.1, "A double click in 3D moves the Plan")
	_check(_seen(camera).distance_to(place) < 0.1, "It moves the 3D view as well")


func _check_filling() -> void:
	var plan: Control = _main.get_node("%Plan")
	var width := plan.size.x
	var centre: Vector2 = plan.centre
	await _click(plan.get_node("Fill"))
	_check(plan.size.x == 1280.0 and not _main.get_node("%Rules").visible, "The Plan fills the window")
	var escape := InputEventKey.new()
	escape.keycode = KEY_ESCAPE
	escape.pressed = true
	_window.push_input(escape, true)
	await _frames()
	_check(plan.size.x == width and _main.get_node("%View3D").visible, "Escape brings all back")
	_check(plan.centre == centre, "Filling the window doesn't move the Plan")


func _check_whole() -> void:
	var view: Control = _main.get_node("%View3D")
	var heading: float = view.get_node("Viewport/Camera").heading
	_check(not _sees_all(), "After the double click, the views show only a part")
	await _click(_main.get_node("%Plan/Whole"))
	await _click(view.get_node("Whole"))
	await _glided()
	_check(_sees_all(), "The buttons bring back the whole Settlement")
	_check(view.get_node("Viewport/Camera").heading == heading, "The 3D view looks the same way")


func _check_horizon() -> void:
	var view: Control = _main.get_node("%View3D")
	var camera: Camera3D = view.get_node("Viewport/Camera")
	var middle := view.size / 2.0
	await _drag(view, MOUSE_BUTTON_RIGHT, middle, middle + Vector2.UP * 90.0)
	var point := Vector2(middle.x, 0.0)
	while view.hit(point) == null:
		point.y += 1.0
	var focus: Vector3 = camera.focus
	var distance: float = camera.distance_m
	await _wheel(view, MOUSE_BUTTON_WHEEL_UP, point)
	_check(camera.focus.distance_to(focus) < distance, "The wheel near the horizon doesn't jump away")


func _check_borders() -> void:
	var plan: Control = _main.get_node("%Plan")
	await _check_border(_main.get_node("%Settings"), Vector2.RIGHT, "of the settings")
	await _check_border(plan, Vector2.RIGHT, "between the Plan and the 3D view")
	await _check_border(plan.get_parent(), Vector2.DOWN, "below the views")
	await _check_border(_main.get_node("%Rules/Parts/SliderScroll"), Vector2.RIGHT, "of the Sliders")


## Drags the border on the right of a part, or below it, and checks that the part grows by as much.
func _check_border(part: Control, way: Vector2, which: String) -> void:
	var length := part.size.dot(way)
	var border := part.size * (Vector2.ONE - way) / 2.0 + way * (length + 3.0)
	await _drag(part, MOUSE_BUTTON_LEFT, border, border + way * 40.0)
	_check(absf(part.size.dot(way) - length - 40.0) < 2.0, "The border %s can be dragged" % which)


func _check_rules() -> void:
	var rules: Control = _main.get_node("%Rules")
	var texts := rules.get_node("%Texts").get_children().filter(func(text: Node) -> bool:
		return text.visible
	)
	_check(
		texts.size() == 1 and texts[0].text.contains('era = "Gründerzeit"') and not texts[0].editable,
		"The rules of the newest Era can be read, and not changed"
	)
	_check(rules.get_node("%Tabs").get_child_count() == 3, "Each Rule File that ships has a tab")


func _check_presets() -> void:
	var titles: Array[String] = []
	for index in _preset().item_count:
		titles.append(_preset().get_item_text(index))
	var made := 0
	for index in titles.size():
		var plan := _plan_now()
		var groups := _groups_now()
		await _drag(_plan(), MOUSE_BUTTON_LEFT, Vector2(100, 200), Vector2(150, 220))
		await _choose(_preset(), index)
		await _settled()
		if _message():
			_check(
				_plan_now() == plan and _groups_now() == groups and _marked().size() == 1,
				"%s keeps the last Settlement and marks what is wrong" % titles[index]
			)
			continue
		made += 1
		_check(
			_plan_now() != plan and _groups_now() != groups and _sees_all() and _marked().is_empty(),
			"%s shows in both views" % titles[index]
		)
	_check(made >= FEWEST_PRESETS, "The library makes at least %d Presets" % FEWEST_PRESETS)


func _check_seed() -> void:
	await _start_again()
	var seed_field: SpinBox = _settings("%Seed")
	await _drag(_plan(), MOUSE_BUTTON_LEFT, Vector2(100, 200), Vector2(150, 220))
	var camera: Camera3D = _main.get_node("%View3D/Viewport/Camera")
	await _wheel(_main.get_node("%View3D"), MOUSE_BUTTON_WHEEL_UP, Vector2(150, 150))
	var before := [_plan().centre, _plan().across_m, camera.transform]
	var plan := _plan_now()
	await _type(seed_field, "7", KEY_ENTER)
	await _settled()
	_check(_plan_now() != plan and _says("seed 7"), "A typed seed counts after Enter")
	_check(
		before == [_plan().centre, _plan().across_m, camera.transform],
		"After a change both views stay where they are"
	)
	_check(_preset().text == "Small town, changed", "The Preset says that the settings have changed")
	await _click_at(seed_field, Vector2(seed_field.size.x - 8.0, 6.0))
	await _settled()
	_check(_says("seed 8"), "The arrows of a number count at once")
	await _click(_settings("%Another"))
	await _settled()
	_check(
		not _says("seed 8") and _says("seed %d" % seed_field.value), "The button takes another seed"
	)


func _check_phases() -> void:
	await _start_again()
	var list: Control = _settings("%Phases")
	var old: Node = _groups_now().district_0
	var plan := _plan_now()
	await _type(list.get_child(1).get_node("%MainBuildings"), "300", KEY_NONE)
	_check(not _main.is_working(), "A number that is being typed doesn't count yet")
	await _click_at(_plan(), _plan().size / 2.0)
	await _settled()
	_check(_plan_now() != plan and _made_of(1) < 400, "A typed number counts after leaving the field")
	_check(_groups_now().district_0 == old, "A District that didn't change isn't handed over again")

	await _choose(list.get_child(1).get_node("%DistrictKind"), 1)
	await _settled()
	_check(_groups_now().size() == 6, "With one District Kind, a Phase has one District")
	plan = _plan_now()
	await _click(list.get_child(1).get_node("%More"))
	await _choose(list.get_child(1).get_node("%Rank"), 4)
	await _settled()
	_check(_plan_now() != plan and not _message(), "The Rank changes the Settlement")
	plan = _plan_now()
	await _click(_settings("%Borough"))
	await _settled()
	_check(_plan_now() != plan and not _message(), "A Borough is another Settlement")
	await _click(_settings("%Borough"))
	await _settled()

	await _click(_settings("%AddPhase"))
	await _settled()
	_check(_eras(list) == ["Pre-industrial", "Gründerzeit", "Contemporary"], "A Phase is added")
	_check(_made_of(2) > 0, "The new Phase is made")
	await _click(list.get_child(2).get_node("%Up"))
	await _settled()
	_check(_eras(list) == ["Pre-industrial", "Contemporary", "Gründerzeit"], "A Phase is moved")
	await _click(list.get_child(2).get_node("%Remove"))
	await _settled()
	_check(_eras(list) == ["Pre-industrial", "Contemporary"], "A Phase is removed")
	var kinds: OptionButton = list.get_child(1).get_node("%DistrictKind")
	plan = _plan_now()
	await _choose(list.get_child(1).get_node("%Era"), 1)
	await _settled()
	_check(
		_eras(list) == ["Pre-industrial", "Gründerzeit"] and _plan_now() != plan, "An Era is chosen"
	)
	_check(
		kinds.selected == 0 and kinds.get_item_text(1) == "Tenements",
		"Another Era brings its own District Kinds"
	)


## The river and the railway. The library makes a river only with a single Phase yet, and no
## railway: so what it can't make only has to come with its message.
func _check_lines() -> void:
	await _choose(_preset(), 0)
	await _settled()
	_check(_children_of("river") == 0, "Without a tick there is no river")
	var river: Control = _settings("%River")
	await _click(river.get_node("%On"))
	await _settled()
	_check(_children_of("river") > 0 and not _message(), "A tick brings the river")
	var plan := _plan_now()
	await _click(river.get_node("%Width/%Fixed"))
	await _type(river.get_node("%Width/%Number"), "60", KEY_ENTER)
	await _settled()
	_check(_plan_now() != plan and not _message(), "The river gets the width that was typed")
	plan = _plan_now()
	await _type(river.get_node("%Width/%Number"), "5000", KEY_ENTER)
	await _settled()
	_check(
		_plan_now() == plan and _message().contains("5000")
		and _marked() == [river.get_node("%Width/%Number")],
		"A river that is too wide is marked"
	)
	await _click(river.get_node("%Width/%Fixed"))
	await _settled()
	_check(not _message(), "Left open again, the width is the library's")
	plan = _plan_now()
	await _choose(river.get_node("%Side"), 1)
	await _settled()
	var north := _plan_now()
	await _choose(river.get_node("%Side"), 3)
	await _settled()
	_check(_plan_now() != north and north != plan, "The river changes its side")
	var railway: Control = _settings("%Railway")
	await _click(railway.get_node("%On"))
	await _settled()
	_check(
		not _message() or _marked() == [railway.get_node("%On")],
		"The railway is made, or the library says why not"
	)


func _check_mistakes() -> void:
	await _start_again()
	var number: SpinBox = _settings("%Phases").get_child(0).get_node("%MainBuildings")
	var plan := _plan_now()
	var groups := _groups_now()
	await _type(number, "5", KEY_ENTER)
	await _settled()
	_check(_message().contains("asks for 5 Main Buildings"), "The library says what is wrong")
	_check(_marked() == [number], "The field that it names is marked")
	_check(_plan_now() == plan and _groups_now() == groups, "The last good Settlement stays")
	await _type(number, "120", KEY_ENTER)
	await _settled()
	_check(not _message() and _marked().is_empty(), "Once corrected, the message goes")
	_check(_plan_now() != plan, "The corrected Settlement shows")
	await _type(number, "20000", KEY_ENTER)
	await _settled()
	_check(_marked().size() == 2, "With too many in all Phases together, each Phase is marked")

	# A mistake while the Plan is drawn: the Settlement still comes, and all of it shows.
	await _start_again()
	await _drag(_plan(), MOUSE_BUTTON_LEFT, Vector2(100, 200), Vector2(150, 220))
	await _choose(_preset(), 3)
	while _main.is_working() and _main.get_node("%Maker").how_far().get("step") != "Plan":
		await get_tree().process_frame
	_settings("%Phases").get_child(0).get_node("%MainBuildings").value = 5
	await _settled()
	_check(
		_message() != "" and _sees_all() and _made_of(5) > 0,
		"A Preset shows all, even when a mistake came while its Plan was drawn"
	)

	# A mistake between the Plan and the 3D view: both still come to show the same Settlement.
	await _start_again()
	groups = _groups_now()
	_main.get_node("%Maker").made.connect(
		func(_made: Dictionary) -> void:
			_settings("%Phases").get_child(0).get_node("%MainBuildings").value = 5,
		CONNECT_ONE_SHOT
	)
	await _choose(_preset(), 3)
	await _settled()
	_check(_message().contains("asks for 5 Main Buildings"), "A mistake can come in between")
	_check(_groups_now() != groups and _sees_all(), "The 3D view still follows the Plan")


func _check_changes_while_working() -> void:
	var plans := [0]
	_main.get_node("%Maker").made.connect(func(_made: Dictionary) -> void: plans[0] += 1)
	await _choose(_preset(), 5)
	var bar: Control = _main.get_node("%Progress")
	_check(not bar.visible, "The progress doesn't show at once")
	var old := _plan_now()
	while not bar.visible and _main.is_working():
		await get_tree().process_frame
	_check(_main.is_working() and bar.get_node("%Step").text != "", "Then it names the step")
	var place: Vector2 = _plan().centre
	await _drag(_plan(), MOUSE_BUTTON_LEFT, Vector2(100, 200), Vector2(150, 220))
	_check(
		_plan().centre != place and _plan_now() == old and _main.is_working(),
		"Meanwhile the old Settlement stays and can be moved"
	)
	await _choose(_preset(), 2)
	await _type(_settings("%Seed"), "11", KEY_ENTER)
	await _type(_settings("%Seed"), "12", KEY_ENTER)
	await _settled()
	_check(plans[0] == 1 and _says("seed 12"), "Only the newest settings are made")
	_check(_made_of(0) > 100 and _settings("%Phases").get_child_count() == 2, "They are those shown")
	_check(_sees_all(), "A Preset shows all, even when a change came before it was ready")
	_check(not bar.visible, "Once all is ready, the progress goes")


func _eras(list: Control) -> Array:
	return list.get_children().map(func(row: Node) -> String: return row.get_node("%Era").text)


func _plan() -> Control:
	return _main.get_node("%Plan")


func _settings(path: NodePath) -> Control:
	return _main.get_node("%Settings").get_node(path)


func _preset() -> OptionButton:
	return _settings("%Preset")


## The Plan that is in the view: another node for each one.
func _plan_now() -> int:
	return _plan().get_node("Drawing").get_child(0).get_instance_id()


## The node of each group in the 3D view: another one after each time it was handed over.
func _groups_now() -> Dictionary:
	var nodes := {}
	var groups: Dictionary = _main.get_node("%View3D")._groups
	for group: String in groups:
		nodes[group] = groups[group].node
	return nodes


func _children_of(group: String) -> int:
	return _groups_now()[group].get_child_count()


## How many Main Buildings stand beside a Phase as really made.
func _made_of(phase: int) -> int:
	return _settings("%Phases").get_child(phase).get_node("%Made").text.to_int()


func _message() -> String:
	return _main.get_node("%Message").text


func _says(text: String) -> bool:
	return _main.get_node("%Size").text.ends_with(text)


## The fields that are marked.
func _marked() -> Array:
	return _main.get_node("%Settings").find_children(
		"*", "ReferenceRect", true, false
	).map(func(mark: Node) -> Node: return mark.get_parent())


func _start_again() -> void:
	await _choose(_preset(), 2)
	await _settled()


## Waits until the app shows what it was asked for, and the views have got where they were going.
func _settled() -> void:
	await _frames()
	while _main.is_working():
		await get_tree().process_frame
	await _frames()


## Whether the whole Settlement is in both views: what the Plan shows, and every Part in 3D.
func _sees_all() -> bool:
	var plan := _plan()
	var camera: Camera3D = _main.get_node("%View3D/Viewport/Camera")
	var shown := Rect2(plan.place_at(Vector2.ZERO), Vector2.ZERO).expand(plan.place_at(plan.size))
	if not shown.encloses(plan._bounds):
		return false
	var picture := camera.get_viewport().get_visible_rect()
	var groups: Dictionary = _main.get_node("%View3D")._groups
	for group: String in groups:
		if not group.begins_with("district"):
			continue
		for part: MeshPart in groups[group].parts:
			var point := part.box().get_center()
			if camera.is_position_behind(point):
				return false
			if not picture.has_point(camera.unproject_position(point)):
				return false
	return true


## The place on the ground that the camera looks at.
func _seen(camera: Camera3D) -> Vector2:
	return Places.place_of(camera.focus)


func _check(holds: bool, what: String) -> void:
	_checked += 1
	if not holds:
		_failed = true
		push_error("Doesn't hold: %s." % what)


func _drag(view: Control, button: MouseButton, from: Vector2, to: Vector2) -> void:
	_press(view, button, from, true)
	for step in 10:
		var motion := InputEventMouseMotion.new()
		motion.button_mask = 1 << (button - 1)
		motion.position = view.global_position + from.lerp(to, (step + 1) / 10.0)
		motion.relative = (to - from) / 10.0
		_window.push_input(motion, true)
	_press(view, button, to, false)
	await _frames()


func _wheel(view: Control, button: MouseButton, point: Vector2) -> void:
	_press(view, button, point, true)
	_press(view, button, point, false)
	await get_tree().process_frame


## Like a hand does it: the mouse moves a little before it lets go.
func _double_click(view: Control, point: Vector2) -> void:
	await _click_at(view, point)
	_press(view, MOUSE_BUTTON_LEFT, point, true, true)
	await _frames()
	var motion := InputEventMouseMotion.new()
	motion.button_mask = MOUSE_BUTTON_MASK_LEFT
	motion.position = view.global_position + point + Vector2.RIGHT
	motion.relative = Vector2.RIGHT
	_window.push_input(motion, true)
	_press(view, MOUSE_BUTTON_LEFT, point + Vector2.RIGHT, false)
	await _glided()


## Opens a list with a click, goes to an entry with the arrow keys and takes it with Enter.
func _choose(list: OptionButton, index: int) -> void:
	_main.get_node("%Settings").ensure_control_visible(list)
	await _frames()
	await _click(list)
	var popup := list.get_popup()
	popup.set_focused_item(index)
	_key(KEY_ENTER)
	await _frames()


## Types over a number, and ends with a key, or stays in the field for KEY_NONE.
func _type(number: SpinBox, text: String, end: Key) -> void:
	_main.get_node("%Settings").ensure_control_visible(number)
	await _frames()
	await _click_at(number, Vector2(20.0, number.size.y / 2.0))
	number.get_line_edit().select_all()
	for letter in text:
		_key(OS.find_keycode_from_string(letter), letter.unicode_at(0))
	if end != KEY_NONE:
		_key(end)
	await _frames()


func _key(key: Key, letter := 0) -> void:
	for pressed: bool in [true, false]:
		var event := InputEventKey.new()
		event.keycode = key
		event.unicode = letter
		event.pressed = pressed
		_window.push_input(event, true)


func _click(control: Control) -> void:
	await _click_at(control, control.size / 2.0)


func _click_at(control: Control, point: Vector2) -> void:
	_press(control, MOUSE_BUTTON_LEFT, point, true)
	_press(control, MOUSE_BUTTON_LEFT, point, false)
	await _frames()


func _press(
	control: Control, button: MouseButton, point: Vector2, pressed: bool, twice := false
) -> void:
	var event := InputEventMouseButton.new()
	event.button_index = button
	event.button_mask = 1 << (button - 1) if pressed else 0
	event.position = control.global_position + point
	event.pressed = pressed
	event.double_click = twice
	_window.push_input(event, true)


## Waits until both views have got where they were going.
func _glided() -> void:
	await get_tree().create_timer(ViewMoves.GLIDE_S + 0.2).timeout


func _frames() -> void:
	for frame in 3:
		await get_tree().process_frame
