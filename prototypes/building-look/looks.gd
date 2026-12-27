# PROTOTYPE. The colours and the light of the three visual directions.
extends RefCounted
# name: [A model, B natural, C picture book]
const COLOURS := {
	"wall_cream": ["f3eee2", "f0e2c0", "f7dfa0"], "wall_white": ["f7f5ef", "f4f0e6", "fdf6e6"], "wall_ochre": ["efe5d0", "e0b566", "f2b13c"], "wall_sand": ["ece5d8", "dbc8a0", "eac893"], "wall_rose": ["f0e4dc", "dda48c", "e8866f"], "wall_grey": ["e6e4de", "c6c6be", "b9c3c4"], "wall_green": ["e6e9dd", "b5c4a0", "9cc08a"], "wall_blue": ["e2e7ea", "aac3cf", "7fb2c9"], "wall_brick": ["e3d3c8", "ab5c45", "b8432f"],
	"stone": ["dcd7cc", "b8b0a0", "c2ab8a"], "firewall": ["e9e2d8", "c2a994", "cf9a7a"], "plinth": ["d5d0c6", "a19a8d", "9a8468"], "concrete": ["dedbd4", "d3d0c8", "e6ddcb"],
	"timber": ["b9a68f", "5f4433", "6b2f1f"], "wood_grey": ["d8d0c2", "9c8f7d", "a98a64"], "wood_brown": ["cdbda6", "85654a", "8d5530"],
	"trim_light": ["ffffff", "f6f0e2", "fff6df"], "trim_stone": ["e9e4d9", "d0c3a4", "f1d9ac"], "frame_white": ["ffffff", "f8f6f0", "ffffff"], "frame_dark": ["8b8f92", "434a4f", "2f4858"],
	"glass": ["8f9aa1", "4f606b", "3f6f88"], "door": ["a08d78", "66482f", "2e6b57"], "shutter": ["b9c0b0", "5e8060", "2f7a68"],
	"railing": ["c3c7c8", "b4babb", "f7f2e6"], "solar": ["7f8b97", "22344b", "1c3f73"], "gold": ["cdb98a", "d0a540", "ffcf3f"], "chimney": ["d5b8a6", "9c5b48", "a9442e"],
	"roof_red": ["d9a28b", "bf5f40", "e0592f"], "roof_redbrown": ["cf9a86", "a2523c", "c4462c"], "roof_brown": ["c4a393", "88594a", "9d4630"], "roof_slate": ["aab0b6", "6a7580", "3f6478"], "roof_tin": ["bcc2c6", "98a1a6", "6d95a3"], "roof_tar": ["c9c5bd", "918d87", "8a7f74"], "roof_green": ["c6d1b4", "93ad68", "9cc255"], "roof_gravel": ["dcdad3", "c4bfb3", "dccfb2"], "roof_anthracite": ["a3a6a8", "555b62", "43536b"], "roof_copper": ["b4cdc3", "76ae9b", "4fb59b"], "roof_edge": ["efe9df", "7c6858", "fbe9c4"],
	"street": ["e4e1da", "bdbab3", "d9cdb8"], "land": ["e6e6da", "b7c592", "c3cf86"], "garden": ["dfe3d2", "a3bd7c", "adc873"], "green": ["d3dcc3", "8fb56a", "9ac265"], "court": ["e6e1d6", "cfc6b4", "e4cfa5"], "plaza": ["ebe5d9", "d8cdb5", "f0dcb0"], "water": ["c3d6dd", "6fa8bd", "52b4cf"], "path": ["efebe1", "ddd2ba", "f3e3bd"], "field": ["e2e3d6", "c2cb9d", "d6d58c"],
	"tree_a": ["bfcfa6", "6b9647", "5da344"], "tree_b": ["c9d6b2", "86a84d", "86bb3d"], "trunk": ["b8a58f", "6b5443", "7a4a2c"] }
# sun: height and direction in degrees, colour, strength; sky light: colour, strength; background
const LIGHTS := [
	{"name": "Soft midday", "sun": [56.0, 215.0, "fff6ea", 0.68], "sky": ["e6edf6", 0.52], "back": "eef0ee"},
	{"name": "Clear afternoon", "sun": [46.0, 228.0, "fff3e0", 0.86], "sky": ["dbe5f2", 0.62], "back": "cfe2f0"},
	{"name": "Low evening sun", "sun": [25.0, 236.0, "ffcf96", 1.05], "sky": ["c3c4e6", 0.62], "back": "f3cfa8"}]
const PRESETS := {"A": {"detail": 0, "windows": 1, "roofs": 0, "colours": 0, "light": 0}, "B": {"detail": 1, "windows": 1, "roofs": 1, "colours": 1, "light": 1}, "C": {"detail": 2, "windows": 2, "roofs": 1, "colours": 2, "light": 2}}
