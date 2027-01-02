extends VBoxContainer
## One Slider: its label, its value and what one drags. Dragging is off until a Slider changes its
## Rule File.


## Shows a Slider, as LibraryLists.rule_files describes it.
func show_slider(slider: Dictionary) -> void:
	%Name.text = slider.label
	%Value.text = "%s %s" % [String.num(slider.value).trim_suffix(".0"), slider.unit]
	%Bar.min_value = slider.min
	%Bar.max_value = slider.max
	%Bar.step = slider.step
	%Bar.value = slider.value
