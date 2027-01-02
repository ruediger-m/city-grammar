extends VBoxContainer
## One Phase in the list.

## Someone moved this Phase: -1 is one place up, 1 is one place down.
signal moved(by: int)
signal removed
## Someone changed one of its settings.
signal changed

const Eras := preload("res://eras.gd")
## What a Phase says when it leaves its District Kind to the Rule File.
const CHOSEN_BY_RULES := "Chosen by the rules"

@onready var _era: OptionButton = %Era
@onready var _district_kind: OptionButton = %DistrictKind


func _ready() -> void:
	for file: Dictionary in Eras.rule_files():
		_era.add_item(file.era)
	_era.item_selected.connect(func(_index: int) -> void:
		_show_district_kinds()
		changed.emit()
	)
	_district_kind.item_selected.connect(func(_index: int) -> void: changed.emit())
	%MainBuildings.value_changed.connect(func(_value: float) -> void: changed.emit())
	%Rank.item_selected.connect(func(_index: int) -> void: changed.emit())
	%Up.pressed.connect(func() -> void: moved.emit(-1))
	%Down.pressed.connect(func() -> void: moved.emit(1))
	%Remove.pressed.connect(func() -> void: removed.emit())
	%More.toggled.connect(func(on: bool) -> void: %RankRow.visible = on)


## The Phase as SettingsOfGodot.hpp has it.
func phase() -> Dictionary:
	var settings := {"era": _era.text, "main_buildings": int(%MainBuildings.value)}
	# The first entry of both lists leaves the value open. The Ranks are in the order of Rank.
	if _district_kind.selected > 0:
		settings.district_kind = _district_kind.get_selected_metadata()
	if %Rank.selected > 0:
		settings.rank = %Rank.selected - 1
	return settings


## Shows such a Phase, and tells nobody.
func show_phase(settings: Dictionary) -> void:
	for index in _era.item_count:
		if _era.get_item_text(index) == settings.era:
			_era.select(index)
	_show_district_kinds()
	for index in range(1, _district_kind.item_count):
		if _district_kind.get_item_metadata(index) == settings.get("district_kind"):
			_district_kind.select(index)
	%MainBuildings.set_value_no_signal(settings.main_buildings)
	%Rank.select(settings.get("rank", -1) + 1)


## Shows how many Main Buildings were really made.
func show_made(count: int) -> void:
	%Made.text = "made %d" % count


## Shows which place this Phase has in a list of so many.
func show_place(index: int, count: int) -> void:
	%Number.text = str(index + 1)
	%Up.disabled = index == 0
	%Down.disabled = index == count - 1
	%Remove.disabled = count == 1


## The control of one of its settings, or the one of its Era for any other name.
func field(setting: String) -> Control:
	if setting == "rank":
		%More.button_pressed = true
	return {
		"main_buildings": %MainBuildings, "district_kind": _district_kind, "rank": %Rank
	}.get(setting, _era)


func _show_district_kinds() -> void:
	%Chip.color = Eras.colour(_era.text)
	_district_kind.clear()
	_district_kind.add_item(CHOSEN_BY_RULES)
	for district_kind in Eras.district_kinds(_era.text):
		_district_kind.add_item(Eras.words(district_kind))
		_district_kind.set_item_metadata(_district_kind.item_count - 1, district_kind)
