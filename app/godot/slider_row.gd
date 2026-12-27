extends VBoxContainer
## One Slider: its label, its value and what one drags. Dragging is off until a Slider changes its
## Rule File.


## Shows a Slider, as example.gd describes it.
func show_slider(slider: Dictionary) -> void:
	%Name.text = slider.label
	%Value.text = "%s %s" % [slider.value, slider.unit]
	%Bar.min_value = slider.min
	%Bar.max_value = slider.max
	%Bar.step = slider.step
	%Bar.value = slider.value
