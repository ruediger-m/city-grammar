extends VBoxContainer
## The rules, with one tab per Era: its Sliders, and the text of its Rule File. The text can be
## typed in, but nothing reads it yet.

const Eras := preload("res://eras.gd")
const Example := preload("res://example/example.gd")
const RuleHighlighter := preload("res://rule_highlighter.gd")
const SliderRow := preload("res://slider_row.tscn")
const RuleText := preload("res://rule_text.tscn")

var _group := ButtonGroup.new()


func _ready() -> void:
	var used := Example.PHASES.map(func(phase: Dictionary) -> String: return phase.era)
	for era: String in Eras.COLOURS:
		var sliders := _slider_list(era)
		%Sliders.add_child(sliders)
		var text: CodeEdit = RuleText.instantiate()
		text.text = Example.rule_file(era)
		text.syntax_highlighter = RuleHighlighter.new()
		text.clear_undo_history()
		%Texts.add_child(text)
		var tab := _tab(era, era in used)
		tab.toggled.connect(func(on: bool) -> void:
			sliders.visible = on
			text.visible = on
		)
		sliders.hide()
		text.hide()
		tab.button_pressed = era == used.back()


func _tab(era: String, used: bool) -> Button:
	var tab := Button.new()
	tab.text = era
	tab.theme_type_variation = "TabButton"
	tab.toggle_mode = true
	tab.button_group = _group
	tab.icon = _square(Eras.COLOURS[era])
	if not used:
		tab.modulate.a = 0.5
		tab.tooltip_text = "Not in this Settlement"
	%Tabs.add_child(tab)
	return tab


func _slider_list(era: String) -> VBoxContainer:
	var list := VBoxContainer.new()
	list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	for district_kind: String in Example.SLIDERS[era]:
		var heading := Label.new()
		heading.text = district_kind
		heading.theme_type_variation = "Heading"
		list.add_child(heading)
		for slider: Dictionary in Example.SLIDERS[era][district_kind]:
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
