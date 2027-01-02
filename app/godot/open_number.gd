extends HBoxContainer
## A number in metres that can stay open. With a tick it is set, without one the program chooses it.

## Someone set the number, changed it or left it open again.
signal changed

@export var title := ""
## What it starts with when someone sets it, in metres.
@export var first_m := 0.0


func _ready() -> void:
	%Fixed.text = title
	%Number.value = first_m
	%Fixed.toggled.connect(func(_on: bool) -> void:
		_show_state()
		changed.emit()
	)
	%Number.value_changed.connect(func(_value: float) -> void: changed.emit())
	_show_state()


## The number in metres, or null while it is open.
func number() -> Variant:
	return %Number.value if %Fixed.button_pressed else null


## Shows a number in metres, or null for an open one, and tells nobody.
func show_number(value: Variant) -> void:
	%Fixed.set_pressed_no_signal(value != null)
	%Number.set_value_no_signal(first_m if value == null else value)
	_show_state()


## The control to mark when the number is wrong.
func field() -> Control:
	return %Number if %Fixed.button_pressed else %Fixed


func _show_state() -> void:
	%Number.visible = %Fixed.button_pressed
	%Open.visible = not %Fixed.button_pressed
