extends VBoxContainer
## The settings of a Line, the river or the railway: whether the Settlement has one and, under the
## tick, its values.

## Someone changed one of them.
signal changed

@export var title := ""
## Whether it has a width to set, as the river has.
@export var has_width := false

## The values that are numbers, by their names in the settings.
@onready var _numbers := {"distance": %Distance, "width": %Width}


func _ready() -> void:
	%On.text = title
	if not has_width:
		%Width.hide()
		_numbers.erase("width")
	%On.toggled.connect(func(on: bool) -> void:
		%Values.visible = on
		changed.emit()
	)
	%Side.item_selected.connect(func(_index: int) -> void: changed.emit())
	for number: Node in _numbers.values():
		number.changed.connect(changed.emit)


## The settings as SettingsOfGodot.hpp has them, or null without this Line.
func settings() -> Variant:
	if not %On.button_pressed:
		return null
	var line := {}
	# The first entry leaves the side open, and the others are in the order of CompassSide.
	if %Side.selected > 0:
		line.side = %Side.selected - 1
	for value: String in _numbers:
		var number: Variant = _numbers[value].number()
		if number != null:
			line[value] = number
	return line


## Shows such settings, and tells nobody.
func show_settings(line: Variant) -> void:
	%On.set_pressed_no_signal(line != null)
	%Values.visible = line != null
	var values: Dictionary = {} if line == null else line
	%Side.select(values.get("side", -1) + 1)
	for value: String in _numbers:
		_numbers[value].show_number(values.get(value))


## The control of one of its values, or its tick for an empty name.
func field(value: String) -> Control:
	return _numbers[value].field() if _numbers.has(value) else %Side if value == "side" else %On
