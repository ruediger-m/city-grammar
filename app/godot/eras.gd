extends RefCounted
## The Eras and what their Rule Files hold, as the library ships them, oldest first.

## The colour of each Era in the app, in the order in which they are listed. An Era that isn't here
## comes last, in grey.
const COLOURS := {
	"Pre-industrial": Color("b99a78"),
	"Gründerzeit": Color("d9796a"),
	"Contemporary": Color("6fb0cf"),
}
const OTHER := Color("9aa2ae")

static var _rule_files: Array = []


## The Rule Files that ship, as LibraryLists.rule_files gives them.
static func rule_files() -> Array:
	if _rule_files.is_empty():
		_rule_files = LibraryLists.rule_files()
		_rule_files.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
			return _place_of(a.era) < _place_of(b.era)
		)
	return _rule_files


## The names of the District Kinds of an Era, as its Rule File has them.
static func district_kinds(era: String) -> PackedStringArray:
	for file: Dictionary in rule_files():
		if file.era == era:
			return file.district_kinds
	return PackedStringArray()


static func colour(era: String) -> Color:
	return COLOURS.get(era, OTHER)


## A name of a Rule File for people: "grown_town" becomes "Grown town".
static func words(name: String) -> String:
	var text := name.replace("_", " ")
	return text.left(1).to_upper() + text.substr(1)


static func _place_of(era: String) -> int:
	var place := COLOURS.keys().find(era)
	return COLOURS.size() if place < 0 else place
