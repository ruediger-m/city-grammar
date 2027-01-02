extends ScrollContainer
## The settings of a Settlement. It checks none of them: the library does, and its message comes
## back with the name of the setting, which is then marked here.

## The settings have changed, and are as SettingsOfGodot.hpp has them. After a Preset was picked,
## "preset" is true.
signal changed(settings: Dictionary, preset: bool)

const Eras := preload("res://eras.gd")
const PhaseRow := preload("res://phase_row.tscn")
## The Main Buildings of a Phase that someone adds.
const FIRST_MAIN_BUILDINGS := 200
const MARK := Color("ff7b72")

var _presets := LibraryLists.presets()
## The Region, which has no field: no Rule File that ships asks about it.
var _region := 0
var _marks: Array[ReferenceRect] = []

@onready var _phases: VBoxContainer = %Phases
@onready var _lines := {"river": %River, "railway": %Railway}


func _ready() -> void:
	for preset: Dictionary in _presets:
		%Preset.add_item(preset.title)
	%Preset.item_selected.connect(_pick)
	%Seed.value_changed.connect(func(_value: float) -> void: _tell())
	%Another.pressed.connect(func() -> void: %Seed.value = randi_range(1, 999999))
	%Borough.toggled.connect(func(_on: bool) -> void: _tell())
	for line: Node in _lines.values():
		line.changed.connect(_tell)
	%AddPhase.pressed.connect(_add_new)


## Picks a Preset by its title, as if someone had done it in the list.
func pick(title: String) -> void:
	for index in %Preset.item_count:
		if %Preset.get_item_text(index) == title:
			%Preset.select(index)
			_pick(index)
			return
	push_error("There is no Preset called %s." % title)


## The settings as SettingsOfGodot.hpp has them.
func settings() -> Dictionary:
	var all := {
		"seed": int(%Seed.value), "borough": %Borough.button_pressed, "region": _region,
		"phases": _phases.get_children().map(func(row: Node) -> Dictionary: return row.phase()),
	}
	for line: String in _lines:
		var values: Variant = _lines[line].settings()
		if values != null:
			all[line] = values
	return all


## Shows how many Main Buildings each Phase has really got: its "made". Phases are also told by
## their "era", because the list may have changed since.
func show_made(phases: Array) -> void:
	var rows := _phases.get_children()
	var eras := rows.map(func(row: Node) -> String: return row.phase().era)
	if eras == phases.map(func(phase: Dictionary) -> String: return phase.era):
		for index in rows.size():
			rows[index].show_made(phases[index].made)


## Marks the setting that a message of the library is about, by its key path, such as
## "phases[0].main_buildings".
func mark(key_path: String) -> void:
	clear_marks()
	for field in _fields(key_path):
		var around := ReferenceRect.new()
		around.border_color = MARK
		around.border_width = 2.0
		around.editor_only = false
		around.mouse_filter = Control.MOUSE_FILTER_IGNORE
		around.set_anchors_preset(Control.PRESET_FULL_RECT)
		field.add_child(around, false, Node.INTERNAL_MODE_BACK)
		_marks.append(around)
		ensure_control_visible(field)


func clear_marks() -> void:
	for around in _marks:
		if is_instance_valid(around):
			around.queue_free()
	_marks.clear()


## The controls of the setting with this key path. None for one that has no control here.
func _fields(key_path: String) -> Array[Control]:
	var parts := key_path.split(".")
	var value := parts[1] if parts.size() > 1 else ""
	if _lines.has(parts[0]):
		return [_lines[parts[0]].field(value)]
	if key_path == "seed":
		return [%Seed]
	if key_path == "borough":
		return [%Borough]
	# All Phases together ask for too many Main Buildings, or too few.
	if key_path == "phases":
		var all: Array[Control] = []
		for row in _phases.get_children():
			all.append(row.field("main_buildings"))
		return all
	if parts[0].begins_with("phases["):
		var index := parts[0].trim_prefix("phases[").to_int()
		if index < _phases.get_child_count():
			return [_phases.get_child(index).field(value)]
	return []


func _pick(index: int) -> void:
	var preset: Dictionary = _presets[index].settings
	_region = preset.region
	%Seed.set_value_no_signal(preset.seed)
	%Borough.set_pressed_no_signal(preset.borough)
	for line: String in _lines:
		_lines[line].show_settings(preset.get(line))
	for row in _phases.get_children():
		_phases.remove_child(row)
		row.queue_free()
	for phase: Dictionary in preset.phases:
		_add(phase)
	%Preset.text = _presets[index].title
	changed.emit(settings(), true)


func _tell() -> void:
	# The Preset says what the settings started from, and no longer what they are.
	%Preset.text = "%s, changed" % _presets[%Preset.selected].title
	changed.emit(settings(), false)


func _add_new() -> void:
	var newest: Dictionary = Eras.rule_files().back()
	_add({"era": newest.era, "main_buildings": FIRST_MAIN_BUILDINGS})
	_tell()


func _add(phase: Dictionary) -> void:
	var row := PhaseRow.instantiate()
	_phases.add_child(row)
	row.show_phase(phase)
	row.changed.connect(_tell)
	row.moved.connect(func(by: int) -> void: _move(row, by))
	row.removed.connect(func() -> void: _remove(row))
	_number()


func _move(row: Control, by: int) -> void:
	_phases.move_child(row, row.get_index() + by)
	_number()
	_tell()


func _remove(row: Control) -> void:
	_phases.remove_child(row)
	row.queue_free()
	_number()
	_tell()


func _number() -> void:
	for row in _phases.get_children():
		row.show_place(row.get_index(), _phases.get_child_count())
