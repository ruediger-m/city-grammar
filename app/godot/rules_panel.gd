extends VBoxContainer
## The rules, with one tab per Era: its Sliders, and the text of its Rule File, as the library ships
## them. Nothing can be changed here yet.

const Eras := preload("res://eras.gd")
const RuleHighlighter := preload("res://rule_highlighter.gd")
const SliderRow := preload("res://slider_row.tscn")
const RuleText := preload("res://rule_text.tscn")
## Without its Era in the Settlement, a tab is dimmed.
const DIMMED := 0.5

var _group := ButtonGroup.new()
## The tab of each Era.
var _tabs := {}


func _ready() -> void:
	for file: Dictionary in Eras.rule_files():
		var sliders := _slider_list(file)
		%Sliders.add_child(sliders)
		var text: CodeEdit = RuleText.instantiate()
		text.text = file.text
		text.syntax_highlighter = RuleHighlighter.new()
		%Texts.add_child(text)
		var tab := _tab(file.era)
		tab.toggled.connect(func(on: bool) -> void:
			sliders.visible = on
			text.visible = on
		)
		sliders.hide()
		text.hide()
		_tabs[file.era] = tab


## Shows which Eras the Settlement has. After a Preset was picked, it opens the rules of the newest
## one, unless the ones that are open belong to the Settlement too.
func show_eras(eras: Array, preset: bool) -> void:
	for era: String in _tabs:
		var used := era in eras
		_tabs[era].modulate.a = 1.0 if used else DIMMED
		_tabs[era].tooltip_text = "" if used else "Not in this Settlement"
	var open := _group.get_pressed_button()
	if preset and (open == null or open.text not in eras):
		_tabs[eras.back()].button_pressed = true


func _tab(era: String) -> Button:
	var tab := Button.new()
	tab.text = era
	tab.theme_type_variation = "TabButton"
	tab.toggle_mode = true
	tab.button_group = _group
	tab.icon = _square(Eras.colour(era))
	%Tabs.add_child(tab)
	return tab


## The Sliders of a Rule File by District Kind. One that several use stands under each of them.
func _slider_list(file: Dictionary) -> VBoxContainer:
	var list := VBoxContainer.new()
	list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	for district_kind: String in file.district_kinds:
		var used: Array = file.sliders.filter(func(slider: Dictionary) -> bool:
			return district_kind in slider.district_kinds
		)
		if used.is_empty():
			continue
		var heading := Label.new()
		heading.text = Eras.words(district_kind)
		heading.theme_type_variation = "Heading"
		list.add_child(heading)
		for slider: Dictionary in used:
			var row := SliderRow.instantiate()
			list.add_child(row)
			row.show_slider(slider)
	return list


func _square(colour: Color) -> Texture2D:
	var gradient := Gradient.new()
	gradient.offsets = PackedFloat32Array([0.0])
	gradient.colors = PackedColorArray([colour])
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.width = 10
	texture.height = 10
	return texture
