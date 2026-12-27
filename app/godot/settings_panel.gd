extends ScrollContainer
## The settings of a Settlement. Only the list of Phases can be tried out so far, and it changes
## nothing but itself.

const Eras := preload("res://eras.gd")
const Example := preload("res://example/example.gd")
const PhaseRow := preload("res://phase_row.tscn")

@onready var _phases: VBoxContainer = %Phases


func _ready() -> void:
	%Preset.text = Example.NAME
	%Seed.value = Example.SEED
	%AddPhase.pressed.connect(_add_new)
	for phase in Example.PHASES:
		_add(phase)


func _add_new() -> void:
	_add({"era": "Contemporary", "main_buildings": 200, "district_kind": Eras.CHOSEN_BY_RULES})


func _add(phase: Dictionary) -> void:
	var row := PhaseRow.instantiate()
	_phases.add_child(row)
	row.show_phase(phase)
	row.moved.connect(func(by: int) -> void: _move(row, by))
	row.removed.connect(func() -> void: _remove(row))
	_number()


func _move(row: Control, by: int) -> void:
	_phases.move_child(row, row.get_index() + by)
	_number()


func _remove(row: Control) -> void:
	_phases.remove_child(row)
	row.queue_free()
	_number()


func _number() -> void:
	for row in _phases.get_children():
		row.show_place(row.get_index(), _phases.get_child_count())
