# Write a Rule File for City Grammar

Write a Rule File for City Grammar for the Era that I describe.

City Grammar is a program that generates Settlements, from villages to parts of a big city, out of rules. A Rule File says how one Era builds: its streets, its Lots, where buildings stand on them and how they look. The guide to Rule Files below explains everything a Rule File can say. Below the guide is a Rule File that ships with the program, as an example.

## Ask me first

Before you write anything, ask me what you need to know, a few questions at a time. Ask at least:

- Where is the place? Which country or region, in the city or in the countryside?
- Which time does the Era cover?
- Which buildings are typical? How many storeys, which roofs, which colours, which windows?
- How dense is it? Do the buildings stand in closed rows, in pairs or alone? Is there a courtyard, a garden or a farmyard behind them?
- Which streets? Grown and crooked, or planned and straight? How wide?
- What does the place have for everyone, such as a church, a market square or a school?

## How to work

- Begin with one District Kind. Once I am happy with it, add the next.
- Always give the whole file, from `format = 1` to the end, in one block, so that I can save it as it is.
- Use only the names that the guide lists: its facts, Shapes, colours, Amenities, roofs, tower tops, techniques and keys. Make up no other names. Only the names of your District Kinds, Sliders, choices and rules are free.
- Where the guide says that something is not carried out yet, or has no effect yet, tell me before you use it.
- Explain in a few sentences what you chose and why, after the file.
- Tell me that I can check the file with `city-grammar check my_era.toml` before I make a Settlement with it, and that `city-grammar rules` lists the Rule Files that ship, which `city-grammar rules <era>` prints, to start from.
- When I paste a message that the program gives, find the line and key that it names, and say what is wrong in one sentence. The guide's section on mistakes has the most common ones. Then give the whole file again, with the mistake fixed and nothing else changed.

## The guide to Rule Files

### Rule Files

This guide is for people who want to change a Rule File, or write their own. You need no programming. If you can read a table, you can follow it.

The words in **bold** at first use, such as **District**, have a fixed meaning. [GLOSSARY.md](https://github.com/ruediger-m/city-grammar/blob/main/GLOSSARY.md) explains them all.

#### What a Rule File is

A **Rule File** says how one **Era** builds. City Grammar reads it and makes a **Settlement** from it. Change the file, and the Settlement changes. The program stays the same.

Three Rule Files ship, in the folder `rules/`:

| Era | File | District Kinds |
|---|---|---|
| Pre-industrial | `rules/pre_industrial.toml` | `village`, `grown_town`, `planned_town`, `green_village` |
| Gründerzeit | `rules/gruenderzeit.toml` | `tenements`, `rows`, `villas` |
| Contemporary | `rules/contemporary.toml` | `apartments`, `inner_city`, `village_edge` |

A **District Kind** is one pattern that an Era builds, such as villages or dense tenements. A Rule File has one or more. Each **District** of a Settlement is built by one of them.

A Rule File is a [TOML](https://toml.io) file: plain text, with a name, `=` and a value on each line. Any text editor opens it. A `#` starts a comment, which the program skips. The rules themselves are short texts in quotation marks, in a small notation of their own: [The notation of the rules](#the-notation-of-the-rules) explains it.

What the program carries out today: it grows the first **Phase** of a Settlement, with the techniques `grown_lanes` and `parallel_streets` for its streets, so the first Phase is of the Pre-industrial Rule File, or of a District Kind whose `streets` are `grids_between_main_streets`, `cut_in_two` or `plain_rows` without a `centre`: then it grows as a later Phase does, with every District Kind of its Era by its share. When every one of them lays out `plain_rows`, as `village_edge` does, it grows along one Main Street through the Centre, with rows of houses on both sides and nothing else at the Centre; the Main Street bends a little there, so a street of the rows nearly always meets it at the Centre on the inner side of the bend. Otherwise it grows round a square at the Centre, or round an ordinary junction in a Borough. A church stands on that square only when a District Kind of the Rule File has an Amenity line `church`, as in the Gründerzeit: the square of the Contemporary Era has none. Four or five Main Streets leave that Centre, and a large Phase adds more further out. A very small one, of 20 or 30 Main Buildings, often takes only the land between two neighbouring Main Streets, and keeps only those two. A first Phase is refused when a District Kind it builds has a choice as its `technique` that could give lanes or parallel streets as well as grids or `plain_rows`, because how it grows would hang on a roll. Later Phases grow round it with `grids_between_main_streets`, `cut_in_two` and `plain_rows`, and so far only those of the Gründerzeit and of `village_edge` are checked. Of the Contemporary Rule File, `apartments` and `inner_city` can start a Settlement or be a later Phase, and make about as many Main Buildings as you ask for. `village_edge` can start a Settlement or be a later Phase, with straight rows of long Blocks, and makes somewhat more Main Buildings than you ask for when it starts one.

#### A first change

1. Open `rules/pre_industrial.toml`.
2. Find the line `roof_pitch = 1.2`. It is in `[grown_town.placement]`.
3. Change it to `roof_pitch = 0.7`.
4. Make a Settlement that starts as a town. Its houses now have flatter roofs: 0.7 m of rise for each metre, instead of 1.2 m.

#### Start from a file that ships, and check yours

The command-line tool `city-grammar` gives you a Rule File to start from, and checks yours. `city-grammar rules` lists the Eras whose Rule Files ship. `city-grammar rules gruenderzeit` prints the Gründerzeit Rule File, byte for byte, so you can save it under a name of your own and change it:

```
city-grammar rules gruenderzeit > my_era.toml
```

Windows PowerShell 5.1, the one that comes with Windows, writes the file in another encoding with `>`, and `check` then finds a mistake at line 1, column 1. There, let `cmd` write it:

```
cmd /c "city-grammar rules gruenderzeit > my_era.toml"
```

The Era may be written as in the file, such as `Gründerzeit`, or as its file name without the ending, in capital or small letters.

`city-grammar check my_era.toml` reads your file and says whether a Settlement can be made with it. It looks at the language first, then at whether each District Kind has what the program needs, such as `streets` and `lots` with a technique and its values, `storeys`, and a rule `Lot`. When all is well, it prints one line with the Era and its District Kinds. Otherwise it prints the first mistake with its line, its column and its key, as `my_era.toml:12:5: village.lots.width: ...`, as [the mistakes people make most](#the-mistakes-people-make-most) shows, and stops there. `city-grammar generate`, and any program that makes a Settlement, refuses a file that isn't complete in the same way, with the same message, when one of its Phases uses the file, and makes nothing. It doesn't check a file that no Phase uses, so an unfinished Era of your own doesn't stand in the way of the others.

A mistake that only comes up with certain facts, such as a width of 0 at one Rank, doesn't show in the text, so `check` then makes six Settlements with your file, in place of the Rule File that ships for its Era, or beside them for an Era of your own, and checks each. Your District Kinds take turns in the order of the file, round and round; with more than six, the rest are left out, and `check` names them. A District Kind with `grown_lanes` or `parallel_streets` streets starts its Settlement. One with `grids_between_main_streets` or `cut_in_two` and no `centre` starts it the first time it has its turn, and every second time after. Any other time it grows as a second Phase, after a `grown_town` of 130 Main Buildings of the Pre-industrial Rule File. Its Phase asks for 100 Main Buildings the first time, then 300, 30, 600, 50 and 1,000, or the nearest number that the District Kind allows, and the Settlements have the seeds 1 to 6. For each one, `check` prints the options of `city-grammar generate` that make it again, with quotes for PowerShell on Windows and for a shell such as bash elsewhere, then how many Main Buildings each Phase made, and `passed`, or why it couldn't be made, or what is wrong with it: buildings, Lots or Blocks that overlap, a Lot that doesn't reach a street, a Block larger than 5 ha, a second Phase that changes the first, an Amenity that is due and missing without a warning. Main Buildings that stray from those asked for by more than 30 % under 100, 25 % up to 499 and 10 % from 500 on are a hint, not a mistake, because the numbers of a new Era are tuned last. At the end it says how many of the six passed. It exits with 0 when all six passed, hints or not, and with 1 for a mistake in the file, a Settlement that can't be made, or anything a check finds. It takes about a second for the Rule Files that ship.

#### How a file is built up

A Rule File has three parts, in this order:

1. `format` and `era`, at the top.
2. The table `sliders`, written `[sliders]`: the numbers that can also be dragged.
3. One table for each District Kind, such as `[village]`, with its parts below it.

Here is a whole Rule File, as small as one that works:

```toml
format = 1
era = "Baroque"

[sliders]
lot_width = { value = 9, min = 6, max = 14, step = 0.5, unit = "m", label = "Lot width" }

[town]
belongs = [ { when = "not rank is village", share = 100 } ]
main_buildings_per_100_m = 10

[town.streets]
technique = "grown_lanes"
centre = "market"
main_street = 9
lane = 6
junctions = 50

[town.lots]
technique = "nearest_front"
width = "lot_width"
depth = 30
leftover = "green"

[town.placement]
storeys = "50%: 2 | 50%: 3"
roof = "gabled"
Lot = [
  { do = "back { 12: Front | rest: Courtyard }" },
  { do = "Front" },
]

[town.buildings]
StreetWall = "across { repeat 2: Window }"
wall_colour = "ochre"

[town.amenities]
market_square = { at_most = 1, where = "centre", area = 1200 }
```

A key that the program doesn't know is a mistake, and the program names the key it expected. Only the keys of `streets` and `lots` are not checked when the file is read: [Techniques](#techniques) says which ones each technique reads.

##### `format` and `era`

`format` is the version of the language. It is the whole number 1, at the top of the file. Without it, the program reads nothing else.

`era` is the name of the Era, a text. A Settlement asks for an Era by this name.

```toml
format = 1
era = "Pre-industrial"
```

##### `[sliders]`

A **Slider** is a number that a person can also drag. Moving it changes the number in the file. Each Slider is a table with six keys, and all six are needed:

| Key | What it is |
|---|---|
| `value` | The number now, in its unit. It lies from `min` to `max`. |
| `min` | The smallest number. It is at least 0. |
| `max` | The largest number. In percent it is at most 100. |
| `step` | How far one step of dragging moves it, above 0. |
| `unit` | `"m"` for metres or `"%"` for percent. |
| `label` | What it is called where it can be dragged, a text. |

```toml
town_lot     = { value = 8.7, min = 6, max = 14, step = 0.1, unit = "m", label = "Lot width" }
joined_share = { value = 60, min = 0, max = 100, step = 5, unit = "%", label = "Yards joined" }
```

Any value below can name a Slider instead of a number, such as `width = "town_lot"`. A Slider in percent can also be a share: see [Choices and shares](#choices-and-shares).

##### A District Kind

The table of a District Kind has its name, such as `[village]`. Its name is free, in lower case. Its keys are these, and each part below says more:

| Key | What it is | Without it |
|---|---|---|
| `based_on` | Another District Kind that it takes everything over from. | It takes nothing over. |
| `belongs` | When it is picked, and for what share. | It is only built where a person names it. |
| `main_buildings_per_100_m` | How many **Main Buildings** fit on 100 m of street front. | With neither it nor `main_buildings_per_hectare`, or with a technique of `streets` that needs it, no Settlement is made with the file. Otherwise the program can't grow it as a first Phase: it says the key is missing. |
| `main_buildings_per_hectare` | How many Main Buildings fit on a hectare of **Blocks**. A later Phase grows a District Kind with it, and so does a first Phase that grows as a later one does, but any other first Phase can't yet: it says that `main_buildings_per_100_m` is missing. | — |
| `choices` | Results picked by chance. | It has none. |
| `streets` | How its streets are laid out. | No Settlement is made with the file. |
| `lots` | How its Blocks are cut into **Lots**. | No Settlement is made with the file. |
| `placement` | Where buildings and open land go on a Lot, and how high the buildings are. | No Settlement is made with the file: it needs `storeys` and the rule `Lot`. |
| `buildings` | How each building looks. | Plain walls, in the colours of [`buildings`](#buildings). |
| `amenities` | What it has for everyone, such as a church. | It has none. |

A District Kind has `main_buildings_per_100_m` or `main_buildings_per_hectare`, not both. Either is one plain number above 0, not a text.

```toml
main_buildings_per_100_m = 5.3
```

###### `based_on`

A District Kind can be based on one other District Kind of the same file, which is not based on another one itself. It then takes over everything it doesn't say itself:

- `belongs`, `streets`, `lots`, the count of Main Buildings, and each key of `placement` and `buildings` that is no rule, each as a whole;
- its choices, rules and Amenities one by one: one of its own replaces the one of the same name, and the others come after those it takes over.

```toml
format = 1
era = "Example"

[village]
belongs = [ { when = "rank is village", share = 100 } ]

[village.choices]
form = { per = "district", from = "34%: green | 33%: road | 33%: crossing" }

[green_village]
based_on = "village"
belongs = []   # or it would take over the shares of village

[green_village.choices]
form = { per = "district", from = "100%: green" }
```

###### `belongs`

`belongs` says when the District Kind is picked for a Phase, and for what share of its Main Buildings. It is a list of cases, each with `when` and `share`. The first case whose `when` holds gives the share, in percent from 0 to 100. The shares of all District Kinds of the file are then scaled so that they add up to 100, and one is picked by chance.

`when` can ask about the [facts for everywhere](#facts) and the Sliders, not about choices. Without `belongs`, or with an empty list, the District Kind is only built where a person names it. At least one District Kind of the file needs a `belongs` that isn't empty, or no Settlement is made with the file.

```toml
belongs = [
  { when = "rank is big_city", share = 80 },
  { when = "phase.main_buildings < 500", share = 60 },
  { when = "phase.main_buildings >= 500", share = 45 },
]
```

###### `choices`

A **Choice** is a result picked by chance, once for each building, Lot, **Pair**, Block or District. Every rule that asks about it there gets the same result. Each choice is a table with `per` and `from`:

- `per` says what it is picked once for: `building`, `lot`, `pair`, `block` or `district`. [What each `per` means](#what-each-per-means) explains them.
- `from` holds the shares it is picked from, such as `"60%: yes | 40%: no"`, or a list of cases whose `do` are such shares.

The results of a choice are all numbers or all words. A choice can't ask about another choice. What its cases can ask depends on its `per`: `district` asks the facts for everywhere, `block` those and `block.area` and `block.depth`, and the others the facts of Lots.

```toml
fullness   = { per = "block", from = "25%: nearly_empty | 50%: normal | 25%: packed" }
house_side = { per = "lot", from = "50%: left | 50%: right" }
rear       = { per = "pair", from = "rear_share: yes | rest: no" }
floors     = { per = "lot", from = [
  { when = "rank is big_city", do = "50%: 4 | 50%: 5" },
  { do = "100%: 3" },
] }
form       = { per = "district", from = "34%: green | 33%: road | 33%: crossing" }
roofing    = { per = "building", from = "34%: slate | 33%: red_brown | 33%: red" }
```

Where a choice may be named:

| Where | Which choices |
|---|---|
| `belongs` and `amenities` | None. |
| `streets` | Those per `district`. |
| `lots` | All but those per `building`, and fewer for some values: see [Techniques](#techniques). |
| The keys of `placement`, such as `storeys` | All but those per `building`, so that all buildings of a Lot can agree. `storeys_at_most` names none. |
| The rules, and the keys of `buildings` | All. |

###### `streets`

`streets` says how the streets of the District Kind are laid out. Its key `technique` names a technique, and the other keys are its values. [Techniques](#techniques) lists each technique and its values.

```toml
technique = "grown_lanes"
centre = "market"
main_street = 8
lane = 6.2
junctions = 46
follow_centre = 50
```

A value of `streets` or `lots` is a number, a calculation, the bare name of a Slider or a choice, or a word for the technique, such as `"market"`. It can also be a list of cases. `streets` can ask the facts for everywhere.

###### `lots`

`lots` says how Blocks are cut into Lots. It is built like `streets`, and can ask the facts of Lots. Its key `leftover` says what happens to land that no Lot takes: [Techniques](#techniques) has its words.

```toml
technique = "nearest_front"
width = [ { when = "use is farm", do = 32 }, { do = 16 } ]
depth = [ { when = "use is farm", do = 62 }, { do = 34 } ]
vary = 20
corner_width = [ { when = "street.main", do = 20 }, { do = 15 } ]
leftover = "green"
```

###### `placement`

`placement` holds the rules that cut each Lot into buildings and **Open land**, and eight keys that say how high each building is and which roof it gets. The program starts each Lot with the rule `Lot`. [The notation of the rules](#the-notation-of-the-rules) explains rules. A key whose name starts with a capital letter is a rule. Any other is one of the eight:

| Key | Unit | Allowed | Without it |
|---|---|---|---|
| `storeys` | storeys above the ground | a number, rounded down and at least 1, or shares of numbers | no Settlement is made with the file; 1 where no case applies |
| `storeys_at_most` | storeys | a number; it lowers `storeys` | no limit |
| `roof` | — | a word of the [roofs](#roofs), or shares of them | `flat` |
| `roof_pitch` | rise over run: 1 is 45° | above 0; it counts for `gabled` and `hipped` roofs only | 1 |
| `base_height` | m | at least 0: the ground floor above the street | 0 |
| `ground_floor_height` | m | at least 0 | as `storey_height` |
| `storey_height` | m | at least 0: each storey above the ground floor | 2.8 |
| `attic_height` | m | at least 0: the wall above the top storey, below the eaves | 0 |

These keys can ask the facts of Placement and `building.part`, and `roof_pitch` also `building.roof`. The roof is picked before its slope. `storeys_at_most` can ask the facts of Placement only. A garage and a shed always have 1 storey. A case that gives no usable number doesn't apply, and the next one is tried.

```toml
storeys = [
  { when = "lot.amenity is school", do = 3 },
  { when = "building.part is side_wing", do = "max(floors - 1, 1)" },
  { do = "floors" },
]
storeys_at_most = [ { when = "street.width < 10", do = 2 } ]
roof = [ { when = "building.part is garage", do = "flat" }, { do = "50%: mansard | 50%: gabled" } ]
roof_pitch = [ { when = "building.roof is hipped", do = 0.9 }, { do = 0.75 } ]
base_height = 0.9
ground_floor_height = 3.9
storey_height = 3.5
attic_height = [ { when = "building.part is main_building", do = 0.6 }, { do = 0 } ]
Lot = "back { 12.5: Front | rest: Courtyard }"
```

###### `buildings`

`buildings` holds the rules for the walls and roofs of each building, and eleven keys for its colours and sizes. The program starts each surface of a building with one rule, if the District Kind has it:

| Rule | Where it starts |
|---|---|
| `StreetWall` | Each free wall at the street. |
| `CourtyardWall` | Each other free wall. |
| `Gable` | Each gable: the triangle under a gabled roof. |
| `StreetRoof` | The side of the roof at the street. |
| `CourtyardRoof` | Each other side of the roof. |

A surface without its rule stays plain. The colour keys take a word of the [colours](#colours), or shares of them:

| Key | Allowed | Without it |
|---|---|---|
| `wall_colour` | a colour for walls | `cream` |
| `ground_floor_colour` | a colour for walls | the colour of the walls |
| `roof_colour` | a colour for roofs | `red` |
| `upper_roof_colour` | a colour for roofs: the flatter upper part of a `mansard`, and the yard side and top of `steep_to_street` | the colour of the roof |
| `frame_colour` | `white_frame` or `dark_frame`, for the window frames | `white_frame` |

The size keys are in metres:

| Key | Allowed | Without it |
|---|---|---|
| `eaves_overhang` | at least 0: how far the eaves stick out | 0.35, but 0.12 on a `mansard`, 0.2 on `steep_to_street` and 0 on `flat` |
| `plinth_height` | at least 0: the stone base along the foot of the walls | as high as `building.base_height` |
| `window_width` | above 0 | 1.0 |
| `window_height` | above 0 | 1.4 |
| `window_sill` | at least 0: the sill above its floor | 0.85 |
| `set_back_floor` | at least 0: how far an extra floor on a `flat` roof is set back; 0 is none | 0 |

These keys can ask all choices and the facts of Buildings, but not `storey.number`, `storey.top` and `wall.faces`, which belong to one part of a building. The rules can ask all of them.

```toml
StreetWall = "up { building.base_height + building.ground_floor_height: GroundFloor | rest: UpperFloors }"
CourtyardWall = "UpperFloors"
GroundFloor = [
  { do = "across { at least 1.9: Windows | 1.9: Door | at least 1.9: Windows }" },
  { do = "Windows" },
]
UpperFloors = "up { repeat building.storey_height: Windows }"
Windows = "across { repeat 1.9: Window }"
Gable = "across { rest: Plain | 1.5: Window | rest: Plain }"
StreetRoof = "across { rest: Plain | 3: Dormer | rest: Plain }"
CourtyardRoof = "across { rest: Plain | 1: Chimney | rest: Plain }"
wall_colour = [ { when = "shutters is yes", do = "white" }, { do = "60%: ochre | 40%: sand" } ]
ground_floor_colour = "stone"
roof_colour = "red_brown"
upper_roof_colour = "slate"
frame_colour = "dark_frame"
eaves_overhang = 0.3
plinth_height = 0.5
window_width = 0.9
window_height = 1.25
window_sill = 0.75
set_back_floor = [ { when = "building.storeys >= 4", do = 2.2 }, { do = 0 } ]
```

###### `amenities`

An **Amenity** is something a Settlement has for everyone, such as a church. Each line of `amenities` has the name of an Amenity, from the [table of Amenities](#amenities-1), and a table with these keys:

| Key | What it is |
|---|---|
| `where` | Where it goes, a word of the [table of places](#where-an-amenity-goes). It is needed. |
| `one_per` | One is due for this many Main Buildings, above 0. |
| `at_most` | How many the Settlement has at most: a whole number above 0. |
| `when` | When the District Kind has it at all, by the facts for everywhere and the Sliders. |
| `width` | Its width in metres. |
| `length` | Its length in metres. |
| `area` | Its area in square metres. |
| `tower_height` | Only for `church`: the height of the tower's walls in metres, without its top. |
| `tower_top` | Only for `church`: a word of the [tower tops](#tower-tops), or shares of them. |

What the program carries out so far: a `church` and a `market_square` with `where = "centre"`, with their `area`, `width` and `length`, and the church's tower. The church at the Centre takes its `area` as its churchyard. A church on a Lot takes `width` and `length` from the line of `church` wherever it stands. `one_per`, `at_most`, `when`, and the other places and Amenities are read and checked, but have no effect yet.

A `park` with `where = "outer_edge"` and a `width`, in a District Kind whose streets are `cut_in_two`, gives a Phase after the first, or a first Phase of such a kind, one park when its `when` holds: a strip `width` metres wide along the border to an older District, or else along the outer edge, where a side of the land is longer than 90 m, with a street 10 m wide beside it. The rest of that piece of land is cut in two, and on more than 6 ha its first cut is the green axis, `green_axis` wide, with four rows of trees, which leads to the park. Two District Kinds with such a line share one park. Where no side is long enough, the log says that the park found no place.

```toml
market_square = { at_most = 1, where = "centre", area = 1400, width = 29, length = 48 }
church        = { where = "centre", width = 20, length = 45, area = 1800, tower_height = 30, tower_top = "50%: pyramid | 50%: spire" }
school        = { one_per = 300, when = "not rank is village", where = "side_street", width = 60 }
```

#### Values

##### Numbers

A number is written as in TOML: `12`, `8.7` or `-3`. Lengths are in metres, areas in square metres and shares in percent. `nan` and `inf` are not numbers that a Rule File can use.

##### Calculations

A calculation is a text that gives a number, such as `"lot.depth - 23"`. It can use numbers, the Sliders, choices whose results are numbers, and facts that are numbers. It calculates with `+`, `-`, `*` and `/`, and with `min(a, b)` and `max(a, b)`, the smaller and the larger of two. `*` and `/` come before `+` and `-`, and brackets `(` `)` group. A calculation that divides by 0 gives no value.

```toml
storeys = "max(floors - 1, 1)"
roof_pitch = "min(1.2, 0.04 * street.width)"
Lot = "back { (lot.depth - 4) / 2: Front | rest: Courtyard }"
```

##### Conditions

A condition is a text that gives yes or no, such as `"lot.corner or street.main"`.

- A fact that is yes or no stands alone: `"lot.corner"`.
- A number is compared with another: `is` for equal, `<`, `<=`, `>` and `>=`.
- A fact or choice with words as values is compared with one of its words by `is`: `"rank is big_city"`.
- `and`, `or` and `not` join them. `not` binds tightest, then `and`, then `or`. Brackets group.

Comparisons don't chain: write `"lot.width > 10 and lot.width < 20"`. A condition that asks a calculation without a value doesn't hold.

```toml
storeys = [
  { when = "lot.corner and not street.main", do = 3 },
  { when = "rank is big_city or (rank is middle_sized_town and lot.width >= 14)", do = 4 },
  { when = "use is farm", do = 1 },
  { do = 2 },
]
Lot = "Front"
```

##### Cases: `do`, `when` and `chance`

Most values can be a list of cases instead of one value. Each case is a table:

- `do` is what the case gives. It is needed.
- `when` is a condition. The case applies only when it holds.
- `chance` is a share in percent, a number from 0 to 100 or a calculation. The case applies only that often.

The first case that applies wins: `when` is asked first, then `chance` is rolled. Put the case without `when` and `chance` last, as the answer for everything else. A plain value is the same as one case with only `do`. A list needs at least one case.

What happens when no case applies depends on the key: a key of `placement` or `buildings` then takes the value from its table above, and a rule leaves its land green or its wall plain.

```toml
Lot = [
  { when = "lot.amenity is church", do = "Church" },
  { when = "not lot.corner", chance = 9, do = "back { 0.4: Wall | rest: Courtyard }" },
  { chance = "rear_share", do = "back { 12.5: Front | 10: Courtyard | rest: RearBuilding }" },
  { do = "back { 12.5: Front | rest: Courtyard }" },
]
```

##### Choices and shares

Shares pick a result by chance, such as `"60%: brick | rest: ochre"`. Each share has a size, `:` and a result, and `|` stands between them.

- The size is a percentage, such as `60%`, a Slider in percent, or `rest`, which is what the others leave.
- The result is a number or a word.
- Without `rest`, the percentages add up to exactly 100. `rest` stands at most once.
- A share that is a Slider needs a `rest`. With every Slider at its `max`, the shares add up to at most 100.

Shares stand in `from` of a choice, and in `storeys`, `roof`, `tower_top` and the colour keys. Shares outside a choice are rolled once for each place they are asked at.

```toml
storeys = "80%: 4 | 20%: 5"
roof = "rear_share: hipped | rest: gabled"
Lot = "Front"
```

##### What each `per` means

| `per` | Picked once for |
|---|---|
| `building` | Each building. Only rules and the keys of `buildings` can ask it. |
| `lot` | Each Lot. |
| `pair` | Each two paired Lots together, which mirror each other. A Lot without a partner is a Pair by itself. |
| `block` | Each Block. |
| `district` | Each District. |

#### The notation of the rules

A rule says how to cut a piece of land, or a wall, into smaller pieces. Each piece goes on to another rule, or becomes a **Shape**: something the program knows how to make, such as `Front` or `Window`. A rule is a text, or a list of cases whose `do` are such texts.

The name of a rule starts with a capital letter, as the names of Shapes do. A rule is one of these:

- the name of a Shape, such as `"Courtyard"`;
- the name of another rule of the same section, such as `"Yard"`;
- a cut: a direction, maybe `from` and a side, then the parts in `{ }`, with `|` between them.

```toml
Lot  = "back { 12.5: Front | rest: Yard }"
Yard = "Courtyard"
```

##### The directions of a cut

`back` cuts from the street to the back of a Lot. A Lot's street is the one along its longest edge at a street, but a Lot that `strips` cut by draws faces the street it was cut from, also where it reaches round a corner to a longer edge at a side street. In this drawing the street is below:

```text
+-----------------------+
|         rest:         |
|         Yard          |
+-----------------------+
|     12.5: Front       |
+-----------------------+
======== street =========
```

`across` cuts along the street, from left to right as seen from the street:

```text
+--------+-------+------+
| 8.5:   | rest: | 7:   |
| Front  | Yard  | Side |
|        |       | Wing |
+--------+-------+------+
======== street =========
```

`up` cuts a wall from the bottom up, storey by storey. It belongs to `buildings`:

```text
+-----------------------+
|      rest: Upper      |
+-----------------------+
|  3.9: GroundFloor     |
+-----------------------+
```

`around` cuts rings from the edge of the land inwards, the outermost first. It belongs to `placement`, and suits a whole Block:

```text
+-----------------------+
| 3: Green              |
|  +-----------------+  |
|  | 16: Edge        |  |
|  |  +-----------+  |  |
|  |  | rest:     |  |  |
|  |  | Court     |  |  |
|  |  +-----------+  |  |
|  +-----------------+  |
+-----------------------+
```

In a ring of `around`, each side of the land is a piece of its own: `across` runs along that side and `back` inwards from it, and `side.number` is 1 on the longest side and counts on round the Block. In `buildings`, `back` and `around` never apply, and in `placement`, `up` never applies.

```toml
Lot   = "around { 3: Green | 16: Edge | rest: Court }"
Edge  = "across { repeat 22: House }"
House = "back { 14: Front | rest: Green }"
Court = [
  { when = "side.number is 1", do = "Playground" },
  { do = "Green" },
]
```

##### `from` and a side

`from` says which side a cut starts from. Without it, `across` starts on the left.

- `left` and `right` are seen from the street. They work in `placement` only.
- `paired_side` is the side of the neighbour that the Lot pairs with, so that two paired Lots mirror each other. It works in `placement` only.
- A choice whose results are only `left` and `right` works in both sections. On a wall, only `across` turns round.

```toml
Lot = "back { 12.5: Front | rest: Wing }"
Wing = "across from paired_side { 5.5: SideWing | rest: Courtyard }"
Barn = "across from house_side { rest: Courtyard | 16: RearBuilding }"
ShedRow = "across from right { rest: Green | 7: Shed }"
```

##### The parts of a cut

Each part is a size, `:` and the name of a Shape or rule. The sizes are in metres, and each can be a calculation.

| Size | Example | What it takes |
|---|---|---|
| a length | `12.5: Front` | That much. |
| `x` | `6 x 9: Garage` | 6 m along the cut, and 9 m across it from its start; the rest across stays green. Not in `around`. |
| `repeat` | `repeat 2.7: Window` | Parts of that length, as many as fit. Not in `around`. |
| `at least` | `at least 3: Green` | That much or more. |
| `rest` | `rest: Courtyard` | What the others leave. Several `rest` share it equally. |

The program shares out a piece like this:

1. The fixed lengths come first, and one copy of each `repeat`. When they are longer than the piece, the cut doesn't fit.
2. Each `repeat` gets as many more copies as fit.
3. What is left goes to the `rest` parts, shared equally. Without `rest`, it stretches the `repeat` parts. Without these, it goes to the `at least` parts, shared equally.
4. What is still left stays at the end: green land in `placement`, a plain wall in `buildings`.

In `around`, `at least` is its size, and the first `rest` takes the inner area. No part comes after it.

```toml
Lot = [
  { do = "back { 4: Green | 6 x 9: Garage | at least 3: Green | 10.5: RearBuilding }" },
  { do = "across { repeat 8: Front | rest: Green }" },
]
```

##### Calling another rule

A part can name another rule of the same section instead of a Shape. That rule then cuts the part. Rules can call each other up to 64 deep, and the cuts can make up to 10,000 parts on one Lot or one wall. A file that goes beyond that has a mistake.

##### When parts don't fit

A case whose cut doesn't fit, or one of whose sizes gives no value, doesn't apply. The next case is tried. So the last case of a rule is the answer for awkward land, such as `{ do = "Front" }`. When no case applies, the land stays green, or the wall stays plain. A Settlement always gets finished.

In `placement`, a building that doesn't fit its piece is tried a little smaller and further back. A building under 2 m either way is left out, and its land stays green.

#### Tables of names

##### Facts

A **Fact** is something a rule can ask about the place it is applied to. "Everywhere" means that `belongs`, `streets`, `amenities` and a choice per `district` can ask it too. The other columns say in which section a fact can be asked: Lots (`lots`, and the choices per `lot`, `pair` and `building`), Placement (`placement`) and Buildings (`buildings`).

| Fact | Meaning | Unit or words | Where |
|---|---|---|---|
| `rank` | How important the place is when the Phase ends. | `village`, `small_town`, `middle_sized_town`, `big_city` | everywhere |
| `region` | The part of Germany the Settlement stands in. | `north`, `centre_and_south` | everywhere |
| `centre.distance` | How far the place is from the **Centre**; 0 for a whole District. | m | everywhere |
| `phase.main_buildings` | The Main Buildings that the Phase asks for. | a count | everywhere |
| `settlement.main_buildings` | The Main Buildings asked for in this Phase and all before it. | a count | everywhere |
| `street.main` | Whether the nearest street is a **Main Street**. | yes or no | Lots, Placement, Buildings |
| `street.width` | The width of the nearest street. | m | Lots, Placement |
| `block.area` | The area of the Block. | m² | Lots, Placement, choices per `block` |
| `block.depth` | How deep the Block is, across its longest side. | m | Lots, Placement, choices per `block` |
| `lot.width` | The width of the Lot along its street. On a Lot cut by draws that isn't a whole Block and more than 2 m wider behind than at its street, as at the slanted end of a Block, only its street front counts, and `Lot` cuts only that width. | m | Placement |
| `lot.depth` | The depth of the Lot, at its shallowest. | m | Placement |
| `lot.area` | The area of the Lot. | m² | Placement |
| `side.number` | In a ring of `around`, the side: 1 on the longest, then on round. 0 outside a ring. | a count | Placement |
| `lot.corner` | Whether the Lot's street front turns by more than 45°. Never at the village edge, where `strips` cuts by draws with `semi_detached`: such a Lot faces the street of its side. | yes or no | Placement |
| `block.park` | Whether the Block lies at a park: a side of it faces one, across its street for more than half its length or right beside it. | yes or no | Placement |
| `street.park` | Whether the side of the Block that the Lot's front lies on faces a park. In a ring of `around`, whether the side of that piece of the ring does. | yes or no | Placement |
| `lot.amenity` | The Amenity the Lot is for. | `none` or a name from [Amenities](#amenities-1) | Placement |
| `lot.cut_for` | What the Lot was cut for, at the village edge, where `strips` cuts by draws with `semi_detached`; `none` for every other Lot. Each of the two Lots of a pair of semi-detached houses was cut for `semi_detached`. | `none`, `single_house`, `semi_detached`, `small_apartment_building` | Placement |
| `building.storeys` | The storeys of the building. | a count | Buildings |
| `building.eaves_height` | The height of its eaves above the street. | m | Buildings |
| `storey.number` | The storey of the piece: 1 for the ground floor. | a count | Buildings, not the keys |
| `building.corner` | Whether the building stands at a corner. | yes or no | Buildings |
| `storey.top` | Whether the piece is in the top storey. | yes or no | Buildings, not the keys |
| `building.roof` | The roof of the building. | a name from [Roofs](#roofs) | Buildings, and `roof_pitch` |
| `building.part` | What the building is. | `main_building`, `side_wing`, `rear_building`, `garage`, `shed`, `bay` | Buildings, and the keys of `placement` |
| `wall.faces` | What the wall faces. | `street`, `courtyard`, `neighbour` | Buildings, not the keys |
| `building.amenity` | The Amenity the building is for. | `none` or a name from [Amenities](#amenities-1) | Buildings |
| `building.base_height` | How far its ground floor lies above the street. | m | Buildings |
| `building.ground_floor_height` | The height of its ground floor. | m | Buildings |
| `building.storey_height` | The height of each storey above. | m | Buildings |
| `building.depth` | The shorter side of the building. | m | Buildings |

"Not the keys" means that the keys of `buildings` can't ask that fact, only its rules.

```toml
belongs = [
  { when = "region is north and centre.distance < 500 and settlement.main_buildings > 100", share = 60 },
  { when = "phase.main_buildings <= 45", share = 40 },
]

[example.lots]
technique = "nearest_front"
width = [ { when = "street.main and street.width > 12", do = 16 }, { do = 12 } ]
depth = [ { when = "block.depth > 80 or block.area > 6000", do = 40 }, { do = 30 } ]
leftover = "green"
```

```toml
Lot = [
  { when = "lot.amenity is church", do = "Church" },
  { when = "block.park or street.park", do = "Green" },
  { when = "lot.corner and lot.width > 15 and lot.area > 400", do = "around { 12: Ring | rest: Courtyard }" },
  { when = "lot.depth > 30", do = "back { 12.5: Front | rest: Courtyard }" },
  { do = "Front" },
]
Ring = [ { when = "side.number is 1", do = "Front" }, { do = "SideWing" } ]
```

```toml
StreetWall = [
  { when = "building.amenity is school", do = "across { repeat 3: Window }" },
  { when = "building.part is garage or building.roof is flat", do = "Plain" },
  { when = "building.storeys >= 3 and building.eaves_height > 10", do = "up { building.base_height + building.ground_floor_height: Shops | rest: Upper }" },
  { do = "Upper" },
]
Upper = "up { repeat building.storey_height: Floor }"
Floor = [
  { when = "storey.top and wall.faces is street", do = "across { repeat 2.7: Balcony }" },
  { when = "storey.number is 2 and not building.corner", do = "across { repeat 2.7: Window }" },
  { do = "across { repeat 2.7: ShutteredWindow }" },
]
CourtyardRoof = [ { when = "building.depth > 10", do = "across { rest: Plain | 1: Chimney | rest: Plain }" } ]
```

##### Shapes

A **Shape** is where a rule ends. Each one belongs to `placement` or `buildings`; only `Bay` is in both, with a meaning in each.

| Shape | Section | What it makes |
|---|---|---|
| `Front` | `placement` | A Main Building. |
| `SideWing` | `placement` | A side wing, which belongs to the Main Building of the Lot. |
| `RearBuilding` | `placement` | A rear building, which belongs to the Main Building of the Lot. |
| `Green` | `placement` | Green open land. |
| `Courtyard` | `placement` | Paved open land. |
| `Bay` | both | In `placement`, a small building against another one, with its storeys, heights and roof. In `buildings`, a bay window from the second storey up. |
| `Garage` | `placement` | A garage, of 1 storey. |
| `Wall` | `placement` | A wall or a fence through the middle of its piece, with a gate of 3 m when it is longer than 5 m. |
| `Church` | `placement` | A church with nave, tower and choir, sized by the line of `church` in `amenities`. |
| `Playground` | `placement` | A small playground in a courtyard. |
| `Shed` | `placement` | A garden shed, of 1 storey. |
| `Window` | `buildings` | A window. |
| `Shops` | `buildings` | Shop windows. |
| `Plain` | `buildings` | A piece of wall or roof with nothing on it. |
| `Door` | `buildings` | A door. |
| `Gateway` | `buildings` | A gate that a cart can pass, to the courtyard or into a barn. |
| `ShutteredWindow` | `buildings` | A window with shutters. |
| `TimberWindow` | `buildings` | A window in timber framing. |
| `TimberWall` | `buildings` | Timber framing without a window. |
| `Balcony` | `buildings` | A tall window with a balcony in front. |
| `FlatBay` | `buildings` | A bay window like `Bay`, but under a flat roof at the top of its piece, so that a cornice can run on above it. |
| `Cornice` | `buildings` | A strip that sticks out under the eaves. |
| `Band` | `buildings` | A flat strip between two storeys. |
| `Dormer` | `buildings` | A small window with a roof of its own, on a roof. |
| `Chimney` | `buildings` | A chimney near the ridge. |
| `SolarPanels` | `buildings` | Solar panels that fill their piece of the roof, on its southern side only. |

The Shapes of a wall make nothing on a roof, and those of a roof make nothing on a wall.

```toml
Lot = [
  { when = "lot.amenity is church", do = "Church" },
  { do = "back { 0.4: Wall | 12: Row | 8: Courtyard | 3: Bay | 6 x 6: Garage | at least 4: Garden }" },
]
Row = "across { rest: Front | 5: SideWing }"
Garden = "across { rest: Green | 6: Playground | 4: Shed | 8: RearBuilding }"
```

```toml
StreetWall = "up { 4: GroundFloor | 0.2: Band | rest: Upper | 0.45: Cornice }"
GroundFloor = "across { at least 3: Shops | 2: Door | 3.6: Gateway | at least 1: Plain }"
Upper = "across { 1: TimberWall | 2: TimberWindow | 2: ShutteredWindow | 2.9: Bay | 2.7: Balcony | rest: Window }"
StreetRoof = "across { rest: Plain | 3: Dormer | 4: SolarPanels | 1: Chimney }"
```

##### Techniques

A technique lays out the streets, or cuts the Lots, of a District Kind. Its name is the value of `technique`. The other keys are its values. These are the techniques that the Rule Files that ship use:

| Technique | In | What it does |
|---|---|---|
| `grown_lanes` | `streets` | A village or an old town that grew: **Main Streets** from the Centre, and above 45 Main Buildings, or with the form `market`, lanes between them. |
| `parallel_streets` | `streets` | A planned town: rows of parallel streets with cross streets, and a market square. |
| `grids_between_main_streets` | `streets` | A grid of streets between the Main Streets. It is read, but not carried out yet. |
| `cut_in_two` | `streets` | Blocks cut in two again and again, with a green axis. It is read, but not carried out yet. |
| `plain_rows` | `streets` | Straight rows of long Blocks, two Lots deep, at the edge of a village, in a Phase after the first. The outer edge of the Settlement gets no street: the row there has houses towards its street only. |
| `nearest_front` | `lots` | Lots along every street front, each taking the land nearest to it. |
| `strips` | `lots` | Lots at right angles to the street, in short runs of equal width. |
| `whole_block` | `lots` | Each Block stays whole, as one Lot. It reads no other value. |

Their values:

| Value | Of | What it is |
|---|---|---|
| `centre` | `grown_lanes` | The form of the Centre: `green`, `road`, `crossing` or `market`, or a choice per `district` of these. `green` and `road` grow no lanes, so they suit up to 45 Main Buildings. `market` needs a `market_square` at the Centre. |
| `main_street` | all of `streets` | The width of a Main Street in m. |
| `lane` | `grown_lanes`, `parallel_streets` | The width of a lane in m. |
| `junctions` | `grown_lanes` | How far apart lanes branch off, in m. |
| `follow_centre` | `grown_lanes` | How much lanes follow the direction of the Centre, in percent; 0 without it. |
| `dead_ends` | `grown_lanes` | How many lanes end without meeting another, in percent; 0 without it. |
| `rows` | `parallel_streets` | How many rows of streets: a whole number from 2 to 12. |
| `row_distance` | `parallel_streets` | How far apart the rows are, in m. |
| `cross_streets` | `parallel_streets` | How far apart the cross streets are, in m. |
| `block_length` | `grids_between_main_streets`, `cut_in_two`, `plain_rows` | The length of a Block in m. No effect yet. |
| `block_depth` | `grids_between_main_streets`, `cut_in_two` | The depth of a Block in m. No effect yet. |
| `side_street` | `grids_between_main_streets` | The width of a side street in m. No effect yet. |
| `wide_street` | `grids_between_main_streets` | The width of a wide street in m. No effect yet. |
| `street` | `cut_in_two`, `plain_rows` | The width of a street in m. No effect yet. |
| `first_streets` | `cut_in_two` | The width of the first streets in m. No effect yet. |
| `first_rounds` | `cut_in_two` | How many rounds of cuts make the first streets. No effect yet. |
| `green_axis` | `cut_in_two` | The width of the green axis in m, which leads to the park of the Phase (see `amenities`). |
| `axis_lean` | `cut_in_two` | How much the green axis leans, in percent. No effect yet. |
| `width` | `nearest_front`, `strips` | The width of a Lot along the street, in m. It is needed. |
| `depth` | `nearest_front`, `strips` | How deep a Lot reaches, in m. It is needed. |
| `vary` | `nearest_front`, `strips` | How much the widths vary, in percent, from 0 to below 100. |
| `corner_width` | `nearest_front`, `strips` | With it, the corners of a Block get a **Corner Lot**, which takes this much of each street. |
| `run` | `strips` | Lots come in runs of 1 to this many of the same width. |
| `short_side_depth` | `strips` | How deep a Lot reaches on a **Short side** of the Block, in m. |
| `semi_detached` | `strips` | The width of each of the two Lots of a pair of semi-detached houses, in m. With it, `strips` mixes such pairs with single houses, and `width` and `vary` count for the single houses only. It needs `semi_detached_share`, and can't go with `run` or `corner_width`. |
| `semi_detached_share` | `strips` | How often a pair of semi-detached houses comes instead of a single house, in percent. It needs `semi_detached`. |
| `small_apartment_building` | `strips` | The width of the Lot of a small apartment building, in m. A District gets two at most. It needs `semi_detached`. |
| `least_depth` | `strips` | How deep a Lot has to be for a house, in m: the smallest setback, house and garden that the rules under `placement` give, together. It is measured where the house stands, in the middle of the width that `lot.width` gives. A shallower Lot, as at the slanted end of a Block, gives its land to a neighbour, or to `leftover` if none can take it. Without it, every Lot stays. It needs `semi_detached`. |
| `leftover` | `nearest_front`, `strips` | What happens to land that no Lot takes. `green` leaves it as green open land. `join` gives each piece to the Lot it shares the longest edge with, and leaves it green if it touches none. `cut` is not carried out yet: the program refuses it. It is needed. |

`corner_width`, and with `strips` every value, is worked out before the Lots are cut. So it can't name a choice per `building`, `lot` or `pair`, and can't have a `chance`.

```toml
[example.streets]
technique = "parallel_streets"
rows = 3
row_distance = 37
cross_streets = 84
main_street = 8
lane = 6.2

[example.lots]
technique = "strips"
width = "lot_width"
corner_width = "1.15 * lot_width"
vary = 14
run = 4
depth = 60
short_side_depth = 30
leftover = "green"
```

```toml
streets = { technique = "grids_between_main_streets", main_street = 24, block_length = 165, block_depth = 80, side_street = 15, wide_street = 20 }
lots = { technique = "whole_block" }
```

```toml
technique = "cut_in_two"
street = 15
main_street = 24
first_streets = 21
first_rounds = 2
green_axis = 40
axis_lean = 30
block_length = 98
block_depth = 66
```

```toml
streets = { technique = "plain_rows", street = 8, main_street = 12, block_length = 125 }
lots = { technique = "strips", width = 18, depth = 28, semi_detached = 10, semi_detached_share = 22, small_apartment_building = 27, least_depth = 15.5, leftover = "join" }
```

```toml
streets = { technique = "grown_lanes", centre = "crossing", main_street = 15, lane = 9, junctions = 55, follow_centre = 90, dead_ends = 15 }
lots = { technique = "nearest_front", width = 16, depth = 34, vary = 20, corner_width = 15, leftover = "cut" }
```

##### Amenities

| Amenity | What it is |
|---|---|
| `green` | The village green, which the form `green` lays out by itself. |
| `market_square` | The market square. A District Kind that has one is an **Old town centre**. |
| `church` | A church, with its churchyard at the Centre. |
| `town_hall` | The town hall. |
| `square` | A square. |
| `school` | A school. |
| `kindergarten` | A kindergarten. |
| `park` | A park. |
| `playground` | A playground. |
| `rain_basin` | A basin that collects rain. |
| `cemetery` | A cemetery. |
| `market_hall` | A market hall. |
| `court` | A court of law. |
| `station` | A railway station. |

##### Where an Amenity goes

| `where` | Where |
|---|---|
| `centre` | At the Centre. |
| `main_street` | On a Main Street. |
| `side_street` | On a street that is no Main Street. |
| `corner` | On a corner. |
| `square` | On a square. |
| `park` | By a park. |
| `outer_edge` | At the outer edge of the Settlement. A `park` with a `width` is a strip that wide along the outer edge of a Phase of `cut_in_two`, or along the border to an older District where that is long enough. |
| `field_side` | On the side towards the fields. |

```toml
green         = { where = "centre" }
market_square = { at_most = 1, where = "centre", area = 1400 }
church        = { one_per = 600, where = "square", width = 26, length = 50, tower_height = 37, tower_top = "spire" }
town_hall     = { at_most = 1, where = "square", width = 40, length = 30 }
square        = { one_per = 250, where = "main_street" }
school        = { one_per = 300, where = "side_street", width = 60 }
kindergarten  = { one_per = 150, where = "side_street", width = 45, length = 40 }
park          = { one_per = 1000, where = "outer_edge" }
playground    = { one_per = 200, where = "park" }
rain_basin    = { at_most = 2, where = "field_side", area = "2 * phase.main_buildings" }
cemetery      = { at_most = 1, where = "outer_edge", area = "20 * settlement.main_buildings" }
market_hall   = { one_per = 1000, when = "rank is big_city", where = "main_street", width = 60 }
court         = { at_most = 1, where = "corner", width = [ { when = "rank is big_city", do = 70 }, { do = 40 } ] }
station       = { at_most = 1, where = "field_side" }
```

##### Roofs

| Roof | What it is |
|---|---|
| `flat` | A flat roof. |
| `gabled` | Slopes on two sides, with upright gables. |
| `hipped` | Slopes on all sides. |
| `mansard` | Steep below and flatter above. |
| `steep_to_street` | Steep at the street, nearly flat behind. |

```toml
roof = "20%: flat | 20%: gabled | 20%: hipped | 20%: mansard | 20%: steep_to_street"
Lot = "Front"
```

##### Tower tops

| Tower top | What it is |
|---|---|
| `saddle_roof` | A roof that slopes on two sides. |
| `pyramid` | A pyramid. |
| `onion` | An onion dome. |
| `spire` | A tall, pointed spire. |

```toml
church = { where = "centre", area = 1350, tower_height = 14.5, tower_top = "25%: saddle_roof | 25%: pyramid | 25%: onion | 25%: spire" }
```

##### Colours

The colours that a Rule File can name. A colour for walls goes into `wall_colour` and `ground_floor_colour`, one for roofs into `roof_colour` and `upper_roof_colour`, and a frame into `frame_colour`.

| Colour | For | Hex |
|---|---|---|
| `cream` | walls | `#f0e2c0` |
| `white` | walls | `#f4f0e6` |
| `ochre` | walls | `#e0b566` |
| `sand` | walls | `#dbc8a0` |
| `rose` | walls | `#dda48c` |
| `grey` | walls | `#c6c6be` |
| `green` | walls | `#b5c4a0` |
| `blue` | walls | `#aac3cf` |
| `brick` | walls | `#ab5c45` |
| `stone` | walls | `#b8b0a0` |
| `light_stone` | walls | `#d0c3a4` |
| `grey_wood` | walls | `#9c8f7d` |
| `brown_wood` | walls | `#85654a` |
| `red` | roofs | `#bf5f40` |
| `red_brown` | roofs | `#a2523c` |
| `brown` | roofs | `#88594a` |
| `slate` | roofs | `#6a7580` |
| `tin` | roofs | `#98a1a6` |
| `tar` | roofs | `#918d87` |
| `planted` | roofs | `#93ad68` |
| `gravel` | roofs | `#c4bfb3` |
| `anthracite` | roofs | `#555b62` |
| `copper` | roofs | `#76ae9b` |
| `white_frame` | frames | `#f8f6f0` |
| `dark_frame` | frames | `#434a4f` |

```toml
wall_colour = "8%: cream | 8%: white | 8%: ochre | 8%: sand | 8%: rose | 8%: grey | 8%: green | 8%: blue | 8%: brick | 8%: stone | 8%: light_stone | 8%: grey_wood | rest: brown_wood"
roof_colour = "10%: red | 10%: red_brown | 10%: brown | 10%: slate | 10%: tin | 10%: tar | 10%: planted | 10%: gravel | 10%: anthracite | rest: copper"
frame_colour = "75%: dark_frame | 25%: white_frame"
```

The program has more colours of its own, for the parts of buildings, the ground, trees and the Surroundings of a Borough. A Rule File can't name them: they are listed here so that a message that names one makes sense.

| Colour | For | Hex |
|---|---|---|
| `fire_wall` | parts of buildings | `#c2a994` |
| `plinth` | parts of buildings | `#a19a8d` |
| `concrete` | parts of buildings | `#d3d0c8` |
| `timber` | parts of buildings | `#5f4433` |
| `light_trim` | parts of buildings | `#f6f0e2` |
| `glass` | parts of buildings | `#4f606b` |
| `door` | parts of buildings | `#66482f` |
| `shutter` | parts of buildings | `#5e8060` |
| `railing` | parts of buildings | `#b4babb` |
| `solar` | parts of buildings | `#22344b` |
| `gold` | parts of buildings | `#d0a540` |
| `chimney` | parts of buildings | `#9c5b48` |
| `roof_edge` | parts of buildings | `#7c6858` |
| `street` | ground | `#bdbab3` |
| `land` | ground | `#b7c592` |
| `garden` | ground | `#a3bd7c` |
| `park` | ground | `#8fb56a` |
| `courtyard` | ground | `#cfc6b4` |
| `square` | ground | `#d8cdb5` |
| `water` | ground | `#6fa8bd` |
| `path` | ground | `#ddd2ba` |
| `field` | ground | `#c2cb9d` |
| `light_leaves` | trees | `#86a84d` |
| `dark_leaves` | trees | `#6b9647` |
| `trunk` | trees | `#6b5443` |
| `surroundings_1` | Surroundings | `#c2bcb0` |
| `surroundings_2` | Surroundings | `#ccc7bc` |
| `surroundings_3` | Surroundings | `#d5d2c8` |
| `surroundings_4` | Surroundings | `#dfddd4` |

##### Words of the notation

These words belong to the notation, so no Slider or choice can be called by them: `is`, `and`, `or`, `not`, `min`, `max`, `rest`, `repeat`, `at`, `least`, `x`, `from`, `back`, `across`, `up` and `around`. `at` and `least` only stand together, as `at least`. The sides after `from` are `paired_side`, `left` and `right`.

#### The mistakes people make most

When a file has a mistake, the program reads none of it. It says the first mistake, with its line, its column and its key, such as `town.placement.Lot`. Here are the mistakes that people make most, each with the message the program gives.

**A misspelt key.** The program suggests the key it knows.

```toml
storeys_atmost = 4
```

Message: no key called `storeys_atmost`. Did you mean `storeys_at_most`?

**A rule whose name starts with a small letter.** The program takes it for a key.

```toml
yard = "Courtyard"
Lot = "back { 12.5: Front | rest: yard }"
```

Message: no key called `yard`: the name of a rule starts with a capital letter

**A misspelt Shape.**

```toml
Lot = "back { 12.5: Frnt | rest: Courtyard }"
```

Message: no shape called `Frnt`. Did you mean `Front`?

**Shares that don't add up to 100.** Add `rest`, or fix the numbers.

```toml
wall_colour = "60%: brick | 30%: sand"
```

Message: shares add up to 90

**A word without `is`.** A fact with words as values needs one of its words.

```toml
Lot = [ { when = "lot.amenity", do = "Church" }, { do = "Front" } ]
```

Message: `lot.amenity` has words as values: compare it with one of them, as in `lot.amenity is none`

**Two comparisons in a row.** Join them with `and`.

```toml
Lot = [ { when = "10 < lot.width < 20", do = "Front" }, { do = "Green" } ]
```

Message: comparisons don't chain: join two of them with `and`

**A fact where it can't be asked.** The [table of facts](#facts) says where each one can be.

```toml
StreetWall = [ { when = "lot.width > 10", do = "Plain" } ]
```

Message: `lot.width` can't be used here

**A choice per building in `placement`.** Make it a choice per `lot`, or ask it in a rule.

```toml
storeys = "width"
```

Message: `width` can't be used here

**A colour in the wrong place.** `brick` is for walls.

```toml
roof_colour = "brick"
```

Message: `brick` is no colour for `roof_colour`, which is `red`, `red_brown`, `brown`, `slate`, `tin`, `tar`, `planted`, `gravel`, `anthracite` or `copper`

**A Slider outside its limits.**

```toml
yard_depth = { value = 15, min = 6, max = 14, step = 1, unit = "m", label = "Depth" }
```

Message: `value` 15 is outside the limits of `yard_depth`, 6 to 14

**A rule as a number.** A rule is always a text in quotation marks.

```toml
Lot = 12
```

Message: a rule is a text, such as "Court", not a number

**No `format` at the top.**

```toml
era = "Baroque"
```

Message: the file needs `format = 1` at its top

## An example: the Rule File of the Pre-industrial Era

```toml
format = 1
era = "Pre-industrial"

[sliders]
joined_share = { value = 60, min = 0, max = 100, step = 5, unit = "%", label = "Yards joined" }
junctions    = { value = 55, min = 40, max = 90, step = 5, unit = "m", label = "Distance between lanes" }
town_lot     = { value = 8.7, min = 6, max = 14, step = 0.1, unit = "m", label = "Lot width" }

# ---------- Villages ----------
[village]
belongs = [ { when = "rank is village", share = 100 } ]
main_buildings_per_100_m = 2.75   # tuned on the list of 200 Settlements, for a village of 150

[village.choices]
form       = { per = "district", from = [
  { when = "phase.main_buildings > 45", do = "100%: crossing" },
  { do = "34%: green | 33%: road | 33%: crossing" },
] }
use        = { per = "lot", from = [
  { when = "street.main and phase.main_buildings <= 45", do = "80%: farm | 20%: cottage" },
  { when = "street.main and centre.distance <= 170", do = "62%: farm | 38%: cottage" },
  { when = "street.main", do = "22%: farm | 78%: cottage" },
  { do = "16%: farm | 84%: cottage" },
] }
house_side = { per = "lot", from = "50%: left | 50%: right" }
gable_on   = { per = "lot", from = "85%: yes | 15%: no" }
yard       = { per = "lot", from = "45%: three_sided | 8%: four_sided | 33%: hook | 14%: loose" }
joined     = { per = "lot", from = "joined_share: yes | rest: no" }   # joined_share is a Slider, 60 %

# How a house looks, rolled once for each building. Only the rules of [village.buildings] ask them.
timber_framing = { per = "building", from = "50%: yes | 50%: no" }
shutters       = { per = "building", from = "45%: yes | 55%: no" }

[village.streets]
technique = "grown_lanes"
centre = "form"
main_street = [ { when = "phase.main_buildings > 45", do = 15 }, { do = 13 } ]
lane = 9
junctions = "junctions"   # a Slider, 55 m
follow_centre = 90
dead_ends = 15

[village.lots]
technique = "nearest_front"
width = [ { when = "use is farm", do = 32 }, { do = 16 } ]
depth = [ { when = "use is farm", do = 62 }, { do = 34 } ]
vary = 20
corner_width = [ { when = "street.main", do = 20 }, { do = 15 } ]
leftover = "green"

[village.placement]
storeys    = [
  { when = "building.part is main_building and lot.amenity is none and (rank is village or rank is small_town)", do = "50%: 1 | 50%: 2" },
  { when = "building.part is main_building and lot.amenity is none and rank is middle_sized_town", do = 2 },
  { when = "building.part is main_building and lot.amenity is none and rank is big_city", do = "50%: 2 | 50%: 3" },
  { do = 1 },
]
roof       = "gabled"
roof_pitch = [ { when = "building.part is shed", do = 0.6 }, { do = 1.05 } ]
base_height = [ { when = "building.part is shed", do = 0 }, { do = 0.35 } ]
ground_floor_height = [
  { when = "building.part is side_wing", do = 3.0 },
  { when = "building.part is rear_building", do = 4.4 },
  { when = "building.part is shed", do = 2.3 },
  { do = 2.6 },
]
storey_height = [
  { when = "building.part is side_wing", do = 3.0 },
  { when = "building.part is rear_building", do = 4.4 },
  { do = 2.5 },
]
Lot = [
  { when = "lot.amenity is church", do = "Church" },
  { when = "use is farm and gable_on is yes and yard is loose", do = "back { 17: HouseRow | 7: Courtyard | 10: LooseBarn | rest: Green }" },
  { when = "use is farm and gable_on is yes and joined is yes and not yard is hook", do = "back { 17: YardRow | 10: RearBuilding | rest: Green }" },
  { when = "use is farm and gable_on is yes", do = "back { 17: YardRow | 6: Courtyard | 10: RearBuilding | rest: Green }" },
  { when = "use is farm", do = "back { 9: LongHouseRow | 12: Courtyard | 10: RearBuilding | rest: Green }" },
  { when = "gable_on is yes", do = "back { 1: Green | 10.5: CottageRow | rest: Garden }" },
  { do = "back { 1: Green | 7.3: LongCottageRow | rest: Garden }" },
]
YardRow = [
  { when = "yard is four_sided", do = "across from house_side { 8.5: Front | rest: GateBuilding | 7: SideWing }" },
  { when = "yard is three_sided", do = "across from house_side { 8.5: Front | rest: GateYard | 7: SideWing }" },
  { do = "across from house_side { 8.5: Front | rest: GateYard }" },
]
HouseRow       = "across from house_side { 8.5: Front | rest: Courtyard }"
LongHouseRow   = "across from house_side { 17: Front | rest: GateYard }"
GateYard       = "back { 0.4: Wall | rest: Courtyard }"
GateBuilding   = "back { 6: SideWing | rest: Courtyard }"
LooseBarn      = "across from house_side { rest: Courtyard | 16: RearBuilding }"
CottageRow     = "across from house_side { 7.3: Front | rest: Green }"
LongCottageRow = "across from house_side { 10.5: Front | rest: Green }"
Garden = [ { chance = 60, do = "back { 5: Green | 5.5: ShedRow | rest: Green }" }, { do = "Green" } ]
ShedRow = "across from house_side { rest: Green | 7: Shed }"

[village.buildings]
# A wall at the street starts with StreetWall, any other free wall with CourtyardWall. A house is
# cut into its ground floor and the storeys above it, which a house of one storey doesn't have.
StreetWall = [
  { when = "building.part is side_wing", do = "StableWall" },
  { when = "building.part is rear_building", do = "BarnWall" },
  { do = "up { building.base_height + building.ground_floor_height: StreetGroundFloor | rest: UpperFloors }" },
]
CourtyardWall = [
  { when = "building.part is side_wing", do = "StableWall" },
  { when = "building.part is rear_building", do = "BarnWall" },
  { do = "up { building.base_height + building.ground_floor_height: GroundFloor | rest: UpperFloors }" },
]
# The door takes the place of a window near the middle: both sides of it are as wide. A wall too
# short for windows beside it keeps the door.
StreetGroundFloor = [
  { do = "across { at least 1.9: HouseWindows | 1.9: Door | at least 1.9: HouseWindows }" },
  { do = "across { rest: Plain | 1.9: Door | rest: Plain }" },
]
GroundFloor  = "HouseWindows"
HouseWindows = "across { repeat 1.9: HouseWindow }"
UpperFloors = "up { repeat building.storey_height: UpperFloor }"
# Timber framing covers the storeys above the ground floor, with a brace at each end of a wall of
# 3.9 m or more.
UpperFloor = [
  { when = "building.amenity is none and timber_framing is yes", do = "across { 1: TimberWall | repeat 1.9: TimberWindow | 1: TimberWall }" },
  { when = "building.amenity is none and timber_framing is yes", do = "across { repeat 1.9: TimberWindow }" },
  { do = "across { repeat 1.9: HouseWindow }" },
]
# Shutters hang only on walls without timber framing, which a house of one storey has only in its
# gables. The town hall has none.
HouseWindow = [
  { when = "building.amenity is none and shutters is yes and (timber_framing is no or building.storeys < 2)", do = "ShutteredWindow" },
  { do = "Window" },
]
# A barn has a gateway in the middle of its long walls: a wall under 12 m, its gable end, has none.
BarnWall = [
  { do = "across { at least 4: SmallWindows | 4: Gateway | at least 4: SmallWindows }" },
  { do = "SmallWindows" },
]
# A stable has a door in the middle of its long walls: its short walls are 7 m at most.
StableWall = [
  { do = "across { at least 4: SmallWindows | 2: Door | at least 4: SmallWindows }" },
  { do = "SmallWindows" },
]
SmallWindows = "across { repeat 4: Window }"
# Small windows in the gables: a row as high as a storey, and one more above where there is room.
Gable = [
  { when = "building.part is side_wing or building.part is rear_building", do = "across { rest: Plain | 1.5: Window | rest: Plain }" },
  { when = "building.amenity is none and timber_framing is yes", do = "up { building.storey_height: TimberGableFloor | rest: TimberGableTop }" },
  { do = "up { building.storey_height: GableFloor | rest: GableTop }" },
]
GableFloor = "across { repeat 1.9: Window }"
GableTop   = "across { rest: Plain | 1.9: Window | rest: Plain }"
# The timbers are cut off along the edges of the gable.
TimberGableFloor = "across { repeat 1.9: TimberWindow }"
TimberGableTop   = [
  { do = "across { repeat 1.25: TimberWall | 1.9: TimberWindow | repeat 1.25: TimberWall }" },
  { do = "across { repeat 1.25: TimberWall }" },
]
# A chimney near the ridge of a house. A house whose gable is at the street has two, one on each
# side of its roof.
CourtyardRoof = [
  { when = "building.part is main_building and building.amenity is none", do = "across { rest: Plain | 1: Chimney | rest: Plain }" },
]
wall_colour = [
  { when = "building.amenity is church", do = "white" },
  { when = "building.part is shed", do = "50%: grey_wood | 50%: brown_wood" },
  { when = "building.part is side_wing or building.part is rear_building", do = "38%: stone | 25%: sand | 37%: brown_wood" },
  # The fields between the timbers. The ground floor keeps the colours of a house.
  { when = "timber_framing is yes", do = "40%: white | 40%: cream | 20%: ochre" },
  { do = "33%: cream | 25%: white | 17%: ochre | 17%: sand | 8%: rose" },
]
# Without a case, the ground floor has the colour of the walls, so that a house without timber
# framing is one colour.
ground_floor_colour = [
  { when = "building.part is main_building and building.amenity is none and timber_framing is yes", do = "33%: cream | 25%: white | 17%: ochre | 17%: sand | 8%: rose" },
]
roof_colour = [
  { when = "building.amenity is church", do = "red" },
  { when = "building.part is shed", do = "50%: red | 50%: brown" },
  { do = "46%: red | 36%: red_brown | 18%: brown" },
]
eaves_overhang = [ { when = "building.part is shed", do = 0 }, { do = 0.35 } ]
plinth_height  = [ { when = "building.part is shed", do = 0 }, { do = 0.55 } ]
window_width  = [ { when = "building.part is side_wing or building.part is rear_building", do = 0.7 }, { do = 0.9 } ]
window_height = [ { when = "building.part is side_wing or building.part is rear_building", do = 0.6 }, { do = 1.25 } ]
window_sill   = [ { when = "building.part is side_wing or building.part is rear_building", do = 1.2 }, { do = 0.75 } ]

# The church's area is that of its churchyard. `tower_height` is the height of the tower's walls,
# without its top.
[village.amenities]
church = { where = "centre", width = [ { when = "phase.main_buildings >= 100", do = 13 }, { do = 12 } ], length = [ { when = "phase.main_buildings >= 100", do = 32 }, { do = 23 } ], area = 1350, tower_height = 14.5, tower_top = "34%: saddle_roof | 33%: pyramid | 33%: onion" }

# ---------- Old town centres ----------
[grown_town]
belongs = [ { when = "not rank is village", share = 50 } ]
main_buildings_per_100_m = 7.5   # tuned on the list of 200 Settlements, for a town of 130

[grown_town.choices]
use        = { per = "lot", from = [ { when = "street.main", do = "24%: wide | 76%: narrow" }, { do = "10%: wide | 90%: narrow" } ] }
house_side = { per = "lot", from = "50%: left | 50%: right" }
gap        = { per = "lot", from = "35%: 0.9 | 65%: 0" }
depth      = { per = "lot", from = "25%: 9 | 50%: 11 | 25%: 13" }
wing       = { per = "lot", from = "60%: yes | 40%: no" }
rear       = { per = "lot", from = "70%: yes | 30%: no" }

# How a house looks, rolled once for each building. Only the rules of [grown_town.buildings] ask
# them.
timber_framing = { per = "building", from = "60%: yes | 40%: no" }
shutters       = { per = "building", from = "45%: yes | 55%: no" }
dormer         = { per = "building", from = "40%: yes | 60%: no" }

[grown_town.streets]
technique = "grown_lanes"
centre = "market"
main_street = 8
lane = 6.2
junctions = 46
follow_centre = 50

[grown_town.lots]
technique = "nearest_front"
width = [ { when = "use is wide", do = 14 }, { do = "town_lot" } ]   # town_lot is a Slider, 8.7 m
depth = 32
vary = 20
corner_width = [ { when = "street.main", do = 9 }, { do = 8 } ]
leftover = "green"

[grown_town.placement]
storeys    = [
  { when = "lot.amenity is town_hall", do = 2 },
  { when = "building.part is main_building and lot.amenity is none and rank is big_city", do = "50%: 3 | 50%: 4" },
  { when = "building.part is main_building and lot.amenity is none", do = "50%: 2 | 50%: 3" },
  { do = 1 },
]
roof       = "gabled"
roof_pitch = 1.2
base_height = 0.35
ground_floor_height = [
  { when = "lot.amenity is town_hall", do = 4.0 },
  { when = "building.part is side_wing", do = 3.0 },
  { when = "building.part is rear_building", do = 4.4 },
  { do = 2.9 },
]
storey_height = [
  { when = "lot.amenity is town_hall", do = 3.6 },
  { when = "building.part is side_wing", do = 3.0 },
  { when = "building.part is rear_building", do = 4.4 },
  { do = 2.5 },
]
Lot = [
  { when = "lot.amenity is church", do = "Church" },
  { when = "lot.amenity is town_hall", do = "back { rest: Front }" },
  { when = "not lot.corner", chance = 9, do = "back { 0.4: Wall | rest: Courtyard }" },
  { when = "gap > 0", do = "back { depth: GapRow | rest: Yard }" },
  { do = "back { depth: Front | rest: Yard }" },
  { do = "Front" },   # too shallow for that row
]
GapRow = "across from house_side { rest: Front | gap: Courtyard }"
Yard = [
  { when = "lot.corner", do = "Courtyard" },
  { when = "wing is yes and rear is yes", do = "back { 7: WingRow | at least 3: Courtyard | 7.5: RearBuilding }" },
  { when = "wing is yes", do = "back { 7: WingRow | rest: Courtyard }" },
  { do = "Courtyard" },
]
WingRow = "across from house_side { 4: SideWing | rest: Courtyard }"

[grown_town.buildings]
# A wall at the street starts with StreetWall, any other free wall with CourtyardWall. A house is
# cut into its ground floor and the storeys above it, which a house of one storey doesn't have.
StreetWall = [
  { when = "building.part is side_wing", do = "StableWall" },
  { when = "building.part is rear_building", do = "BarnWall" },
  { do = "up { building.base_height + building.ground_floor_height: StreetGroundFloor | rest: UpperFloors }" },
]
CourtyardWall = [
  { when = "building.part is side_wing", do = "StableWall" },
  { when = "building.part is rear_building", do = "BarnWall" },
  { do = "up { building.base_height + building.ground_floor_height: GroundFloor | rest: UpperFloors }" },
]
# The door takes the place of a window near the middle: both sides of it are as wide. A wall too
# short for windows beside it keeps the door.
StreetGroundFloor = [
  { do = "across { at least 1.9: HouseWindows | 1.9: Door | at least 1.9: HouseWindows }" },
  { do = "across { rest: Plain | 1.9: Door | rest: Plain }" },
]
GroundFloor  = "HouseWindows"
HouseWindows = "across { repeat 1.9: HouseWindow }"
UpperFloors = "up { repeat building.storey_height: UpperFloor }"
# Timber framing covers the storeys above the ground floor, with a brace at each end of a wall of
# 3.9 m or more.
UpperFloor = [
  { when = "building.amenity is none and timber_framing is yes", do = "across { 1: TimberWall | repeat 1.9: TimberWindow | 1: TimberWall }" },
  { when = "building.amenity is none and timber_framing is yes", do = "across { repeat 1.9: TimberWindow }" },
  { do = "across { repeat 1.9: HouseWindow }" },
]
# Shutters hang only on walls without timber framing, which a house of one storey has only in its
# gables. The town hall has none.
HouseWindow = [
  { when = "building.amenity is none and shutters is yes and (timber_framing is no or building.storeys < 2)", do = "ShutteredWindow" },
  { do = "Window" },
]
# A barn has a gateway in the middle of its long walls: those along the Lot's width, 8 m and more,
# where its gable ends are 7.5 m.
BarnWall = [
  { do = "across { at least 2: SmallWindows | 4: Gateway | at least 2: SmallWindows }" },
  { do = "SmallWindows" },
]
# A stable has a door in the middle of its long walls: 7 m, where its short walls are 4 m.
StableWall = [
  { do = "across { at least 2: SmallWindows | 2: Door | at least 2: SmallWindows }" },
  { do = "SmallWindows" },
]
# Beside a gateway or a door there is often less than 4 m: one window in the middle.
SmallWindows = [
  { do = "across { repeat 4: Window }" },
  { do = "across { rest: Plain | 1.5: Window | rest: Plain }" },
]
# Small windows in the gables: a row as high as a storey, and one more above where there is room.
Gable = [
  { when = "building.part is side_wing or building.part is rear_building", do = "across { rest: Plain | 1.5: Window | rest: Plain }" },
  { when = "building.amenity is none and timber_framing is yes", do = "up { building.storey_height: TimberGableFloor | rest: TimberGableTop }" },
  { do = "up { building.storey_height: GableFloor | rest: GableTop }" },
]
GableFloor = "across { repeat 1.9: Window }"
GableTop   = "across { rest: Plain | 1.9: Window | rest: Plain }"
# The timbers are cut off along the edges of the gable.
TimberGableFloor = "across { repeat 1.9: TimberWindow }"
TimberGableTop   = [
  { do = "across { repeat 1.25: TimberWall | 1.9: TimberWindow | repeat 1.25: TimberWall }" },
  { do = "across { repeat 1.25: TimberWall }" },
]
# A single dormer on the side of the roof at the street.
StreetRoof = [
  { when = "building.part is main_building and building.amenity is none and dormer is yes", do = "across { rest: Plain | 3: Dormer | rest: Plain }" },
]
# A chimney near the ridge of a house. A house whose gable is at the street has two, one on each
# side of its roof.
CourtyardRoof = [
  { when = "building.part is main_building and building.amenity is none", do = "across { rest: Plain | 1: Chimney | rest: Plain }" },
]
wall_colour = [
  { when = "building.amenity is church", do = "cream" },
  { when = "building.amenity is town_hall", do = "rose" },
  { when = "building.part is shed", do = "50%: grey_wood | 50%: brown_wood" },
  { when = "building.part is side_wing or building.part is rear_building", do = "38%: stone | 25%: sand | 37%: brown_wood" },
  # The fields between the timbers. The ground floor keeps the colours of a house.
  { when = "timber_framing is yes", do = "40%: white | 40%: cream | 20%: ochre" },
  { do = "33%: cream | 25%: white | 17%: ochre | 17%: sand | 8%: rose" },
]
# Without a case, the ground floor has the colour of the walls, so that a house without timber
# framing is one colour.
ground_floor_colour = [
  { when = "building.part is main_building and building.amenity is none and timber_framing is yes", do = "33%: cream | 25%: white | 17%: ochre | 17%: sand | 8%: rose" },
]
roof_colour = [
  { when = "building.amenity is church", do = "red_brown" },
  { when = "building.part is shed", do = "50%: red | 50%: brown" },
  { do = "46%: red | 36%: red_brown | 18%: brown" },
]
# The top of the church's tower.
upper_roof_colour = [ { when = "building.amenity is church", do = "slate" } ]
eaves_overhang = [ { when = "building.part is shed", do = 0 }, { do = 0.35 } ]
plinth_height  = [ { when = "building.part is shed", do = 0 }, { do = 0.55 } ]
window_width  = [ { when = "building.amenity is town_hall", do = 1.1 }, { when = "building.part is side_wing or building.part is rear_building", do = 0.7 }, { do = 0.9 } ]
window_height = [ { when = "building.amenity is town_hall", do = 1.9 }, { when = "building.part is side_wing or building.part is rear_building", do = 0.6 }, { do = 1.25 } ]
window_sill   = [ { when = "building.part is side_wing or building.part is rear_building", do = 1.2 }, { do = 0.75 } ]

# The market square makes it an old town centre, with its corner buildings cut back to 12 m. The
# church's area is that of its churchyard. `tower_height` is the height of the tower's walls,
# without its top.
[grown_town.amenities]
market_square = { at_most = 1, where = "centre", area = 1400, width = 29, length = 48 }
church        = { where = "centre", width = 20, length = 45, area = 1800, tower_height = 30, tower_top = "50%: pyramid | 50%: spire" }
town_hall     = { where = "square", width = 12, length = 12 }

[planned_town]
based_on = "grown_town"
belongs = [ { when = "not rank is village", share = 50 } ]
main_buildings_per_100_m = 8   # tuned on the list of 200 Settlements, for a town of 130

[planned_town.streets]
technique = "parallel_streets"
rows = 3
row_distance = 37
cross_streets = 84
main_street = 8
lane = 6.2

[planned_town.lots]
technique = "nearest_front"
width = [ { when = "use is wide", do = 14 }, { do = 7.8 } ]
depth = 32
vary = 8
corner_width = [ { when = "street.main", do = 9 }, { do = 8 } ]
leftover = "green"

[planned_town.choices]
use  = { per = "lot", from = "3%: wide | 97%: narrow" }
gap  = { per = "lot", from = "100%: 1.7" }
wing = { per = "lot", from = "30%: yes | 70%: no" }

# The market square takes the place of 48 m of Lots along the Main Street: 48 m of the 29.9 m of land
# between the Main Street and the lane beside it.
[planned_town.amenities]
market_square = { at_most = 1, where = "centre", area = 1435 }

# ---------- Villages round a green ----------
[green_village]
based_on = "village"
belongs = []   # or it would take over the shares of village
main_buildings_per_100_m = 3.35   # tuned on the list of 200 Settlements, for a village of 20

[green_village.choices]
form = { per = "district", from = "100%: green" }
```
