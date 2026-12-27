# PROTOTYPE. The colours and the light of the three visual directions.
extends RefCounted
# name: [A model, B natural, C picture book]
const COLOURS := {
	"wall_cream": ["f3eee2", "e6d9bd", "f7dfa0"], "wall_white": ["f7f5ef", "ebe7dc", "fdf6e6"], "wall_ochre": ["efe5d0", "d3ac68", "f2b13c"], "wall_sand": ["ece5d8", "cdbb98", "eac893"], "wall_rose": ["f0e4dc", "cf9f88", "e8866f"], "wall_grey": ["e6e4de", "b5b2a8", "b9c3c4"], "wall_green": ["e6e9dd", "a9b290", "9cc08a"], "wall_blue": ["e2e7ea", "a3b1b8", "7fb2c9"], "wall_brick": ["e3d3c8", "97503c", "b8432f"],
	"stone": ["dcd7cc", "a89f8d", "c2ab8a"], "firewall": ["e9e2d8", "b39a86", "cf9a7a"], "plinth": ["d5d0c6", "8f887b", "9a8468"], "concrete": ["dedbd4", "c4c0b7", "e6ddcb"],
	"timber": ["b9a68f", "553c2b", "6b2f1f"], "wood_grey": ["d8d0c2", "8a7c6a", "a98a64"], "wood_brown": ["cdbda6", "6d523c", "8d5530"],
	"trim_light": ["ffffff", "efe8d8", "fff6df"], "trim_stone": ["e9e4d9", "c2b496", "f1d9ac"], "frame_white": ["ffffff", "f1efe8", "ffffff"], "frame_dark": ["8b8f92", "3b4044", "2f4858"],
	"glass": ["8f9aa1", "46525a", "3f6f88"], "door": ["a08d78", "5a3f2c", "2e6b57"], "gate": ["a08d78", "4c382a", "7c3a22"], "shutter": ["b9c0b0", "54694f", "2f7a68"],
	"railing": ["c3c7c8", "8b9193", "f7f2e6"], "railing_iron": ["9a9c9d", "33363a", "29343f"], "solar": ["7f8b97", "1e2c40", "1c3f73"], "gold": ["cdb98a", "c49a3e", "ffcf3f"], "chimney": ["d5b8a6", "8a5140", "a9442e"],
	"roof_red": ["d9a28b", "a4543a", "e0592f"], "roof_redbrown": ["cf9a86", "874533", "c4462c"], "roof_brown": ["c4a393", "6e4636", "9d4630"], "roof_slate": ["aab0b6", "565c64", "3f6478"], "roof_tin": ["bcc2c6", "84898c", "6d95a3"], "roof_tar": ["c9c5bd", "77736b", "8a7f74"], "roof_green": ["c6d1b4", "8a985f", "9cc255"], "roof_gravel": ["dcdad3", "b4afa3", "dccfb2"], "roof_anthracite": ["a3a6a8", "43464a", "43536b"], "roof_copper": ["b4cdc3", "6fa08f", "4fb59b"], "roof_edge": ["efe9df", "6b5a4c", "fbe9c4"],
	"street": ["e4e1da", "a9a59c", "d9cdb8"], "land": ["e6e6da", "b5b48f", "c3cf86"], "garden": ["dfe3d2", "a1a97c", "adc873"], "green": ["d3dcc3", "8fa06a", "9ac265"], "court": ["e6e1d6", "b9ae98", "e4cfa5"], "plaza": ["ebe5d9", "c3b79f", "f0dcb0"], "water": ["c3d6dd", "6f93a0", "52b4cf"], "path": ["efebe1", "cbbfa5", "f3e3bd"], "field": ["e2e3d6", "bcb891", "d6d58c"],
	"tree_a": ["bfcfa6", "5f7a3d", "5da344"], "tree_b": ["c9d6b2", "74893f", "86bb3d"], "trunk": ["b8a58f", "5c4736", "7a4a2c"] }
# sun: height and direction in degrees, colour, strength; sky light: colour, strength; background
const LIGHTS := [
	{"name": "Soft midday", "sun": [56.0, 215.0, "fff6ea", 0.68], "sky": ["e6edf6", 0.52], "back": "eef0ee"},
	{"name": "Clear afternoon", "sun": [40.0, 232.0, "fff1dc", 0.95], "sky": ["c9d6e8", 0.55], "back": "c9d9e6"},
	{"name": "Low evening sun", "sun": [25.0, 236.0, "ffcf96", 1.05], "sky": ["c3c4e6", 0.62], "back": "f3cfa8"}]
const PRESETS := {"A": {"detail": 0, "roofs": 0, "colours": 0, "light": 0}, "B": {"detail": 1, "roofs": 1, "colours": 1, "light": 1}, "C": {"detail": 2, "roofs": 1, "colours": 2, "light": 2}}
