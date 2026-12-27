extends RefCounted
## The stand-in for a generated Settlement: a small town from a prototype, with its Phases, Rule
## Files and Sliders. The app has all of it from here. Once the library generates Settlements, this
## folder goes, with the lines that use it in main.gd, settings_panel.gd and rules_panel.gd.

const NAME := "Small town"
const SEED := 3

## The Phases, oldest first. "made" is the number of Main Buildings really made.
const PHASES: Array[Dictionary] = [
	{"era": "Pre-industrial", "main_buildings": 130, "kind": "Old town centre, grown", "made": 123},
	{"era": "Gründerzeit", "main_buildings": 900, "kind": "Chosen by the rules", "made": 902},
]

## The Sliders of each Era, by District Kind, with the values in the Rule Files next to this script.
const SLIDERS := {
	"Pre-industrial": {
		"Village": [
			{"label": "Yards joined", "value": 60, "min": 0, "max": 100, "step": 5, "unit": "%"},
			{"label": "Distance between lanes", "value": 55, "min": 40, "max": 90, "step": 5, "unit": "m"},
		],
		"Old town centre": [
			{"label": "Lot width", "value": 8.7, "min": 6, "max": 14, "step": 0.1, "unit": "m"},
		],
	},
	"Gründerzeit": {
		"Dense tenements": [
			{"label": "Lot width", "value": 18, "min": 12, "max": 30, "step": 0.5, "unit": "m"},
			{"label": "Block length", "value": 140, "min": 80, "max": 220, "step": 10, "unit": "m"},
			{"label": "Rear buildings", "value": 50, "min": 0, "max": 100, "step": 5, "unit": "%"},
		],
		"Middle-class rows": [
			{"label": "Lot width", "value": 8, "min": 5.5, "max": 12, "step": 0.5, "unit": "m"},
		],
		"Villas": [
			{"label": "Lot width", "value": 20, "min": 16, "max": 34, "step": 1, "unit": "m"},
		],
	},
	"Contemporary": {
		"Apartment area": [
			{"label": "Block length", "value": 100, "min": 70, "max": 160, "step": 5, "unit": "m"},
		],
		"Inner city": [
			{"label": "Block length", "value": 98, "min": 70, "max": 160, "step": 2, "unit": "m"},
			{"label": "Gaps between buildings", "value": 12, "min": 0, "max": 40, "step": 2, "unit": "%"},
		],
		"Village edge": [
			{"label": "Length of a row", "value": 125, "min": 80, "max": 200, "step": 5, "unit": "m"},
		],
	},
}

const RULE_FILES := {
	"Pre-industrial": "res://example/pre_industrial.toml",
	"Gründerzeit": "res://example/gruenderzeit.toml",
	"Contemporary": "res://example/contemporary.toml",
}


## The ground and the buildings, in metres east and north of the Centre:
## - "ground": a list of areas in drawing order, each with its "kind", such as "street", and its
##   "rings", none of which is a hole
## - "buildings": each with its "part", such as "main_building", the index of its "phase", its
##   "storeys" and its "ring"
## Each ring is a PackedVector2Array and runs anticlockwise, seen with north up.
static func layout() -> Dictionary:
	var data: Dictionary = JSON.parse_string(_text("res://example/small_town.json"))
	for area: Dictionary in data.ground:
		area.rings = area.rings.map(_ring)
	for building: Dictionary in data.buildings:
		building.ring = _ring(building.ring)
	return data


## The text of an Era's Rule File. The one for the Pre-industrial Era is several hundred lines long,
## to try out whether the text field stays quick: from line 130 on it repeats itself.
static func rule_file(era: String) -> String:
	var text := _text(RULE_FILES[era])
	if era != "Pre-industrial":
		return text
	var districts := text.substr(text.find("# ----------"))
	for copy in range(2, 7):
		text += "\n# ========== Copy %d, only to make this file long ==========\n\n" % copy + districts
	return text


static func _ring(numbers: Array) -> PackedVector2Array:
	var ring := PackedVector2Array()
	for i in range(0, numbers.size(), 2):
		ring.append(Vector2(numbers[i], numbers[i + 1]))
	return ring


static func _text(path: String) -> String:
	return FileAccess.get_file_as_string(path)
