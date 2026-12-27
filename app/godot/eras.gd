extends RefCounted
## The Eras, oldest first, each with its colour in the app and its District Kinds.

const COLOURS := {
	"Pre-industrial": Color("b99a78"),
	"Gründerzeit": Color("d9796a"),
	"Contemporary": Color("6fb0cf"),
}
## What a Phase says when it leaves its District Kind to the Rule File.
const CHOSEN_BY_RULES := "Chosen by the rules"
const DISTRICT_KINDS := {
	"Pre-industrial": ["Village", "Old town centre, grown", "Old town centre, planned"],
	"Gründerzeit": ["Dense tenements", "Middle-class rows", "Villas"],
	"Contemporary": ["Apartment area", "Inner city", "Village edge"],
}
