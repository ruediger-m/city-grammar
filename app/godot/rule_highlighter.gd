extends SyntaxHighlighter
## The colours of a Rule File: headings, names, numbers, texts and comments.

const HEADING := Color("8fd19e")
const NAME := Color("8fc7ff")
const NUMBER := Color("d19ad8")
const TEXT := Color("e5c07b")
const COMMENT := Color("7a8290")
const OTHER := Color("d6dae0")

static var _pieces := RegEx.create_from_string(
	r'(?<comment>#.*$)|(?<text>"[^"]*"?)|(?<heading>^\s*\[[\w.]+\])'
	+ r'|(?<name>\w+)(?=\s*=)|(?<number>\b\d+(\.\d+)?\b)'
)


func _get_line_syntax_highlighting(line: int) -> Dictionary:
	var colours := {}
	for piece in _pieces.search_all(get_text_edit().get_line(line)):
		colours[piece.get_start()] = {"color": _colour(piece)}
		colours[piece.get_end()] = {"color": OTHER}
	return colours


func _colour(piece: RegExMatch) -> Color:
	if piece.get_start("comment") >= 0:
		return COMMENT
	if piece.get_start("text") >= 0:
		return TEXT
	if piece.get_start("heading") >= 0:
		return HEADING
	return NAME if piece.get_start("name") >= 0 else NUMBER
