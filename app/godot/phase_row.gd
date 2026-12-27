extends VBoxContainer
## One Phase in the list.

## Someone moved this Phase: -1 is one place up, 1 is one place down.
signal moved(by: int)
signal removed

const Eras := preload("res://eras.gd")

@onready var _era: OptionButton = %Era
@onready var _district_kind: OptionButton = %DistrictKind


func _ready() -> void:
	for era: String in Eras.COLOURS:
		_era.add_item(era)
	_era.item_selected.connect(func(_index: int) -> void: _show_district_kinds())
	%Up.pressed.connect(func() -> void: moved.emit(-1))
	%Down.pressed.connect(func() -> void: moved.emit(1))
	%Remove.pressed.connect(func() -> void: removed.emit())
	%More.toggled.connect(func(on: bool) -> void: %RankRow.visible = on)


## Shows a Phase, as example.gd describes it. Without "made", nothing has been made yet.
func show_phase(phase: Dictionary) -> void:
	_select(_era, phase.era)
	_show_district_kinds()
	_select(_district_kind, phase.district_kind)
	%MainBuildings.value = phase.main_buildings
	if phase.has("made"):
		%Made.text = "made %d" % phase.made


## Shows which place this Phase has in a list of so many.
func show_place(index: int, count: int) -> void:
	%Number.text = str(index + 1)
	%Up.disabled = index == 0
	%Down.disabled = index == count - 1
	%Remove.disabled = count == 1


func _show_district_kinds() -> void:
	var era := _era.get_item_text(_era.selected)
	%Chip.color = Eras.COLOURS[era]
	_district_kind.clear()
	_district_kind.add_item("Chosen by the rules")
	for district_kind: String in Eras.DISTRICT_KINDS[era]:
		_district_kind.add_item(district_kind)


func _select(list: OptionButton, text: String) -> void:
	for index in list.item_count:
		if list.get_item_text(index) == text:
			list.select(index)
