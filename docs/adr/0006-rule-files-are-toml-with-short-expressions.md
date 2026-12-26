# Rule Files are TOML with short expressions

A Rule File is a [TOML](https://toml.io) file. Names, values and Sliders are plain TOML, and each rule is a short text in it, in a small notation of our own:

```toml
format = 1

Yard = [
  { chance = "rear_share", do = "back { 11: Court | 10.5: RearBuilding | at least 6: Green }" },
  { do = "Court" },
]
```

Streets and Lots need little more than a technique's name and its numbers, which TOML says well. Placement and Buildings need rules inside rules, which become long and hard to read as plain data. The same Gründerzeit Block took 53 lines as plain data, 35 in this form and 29 in a language of its own. Those six lines more save us from writing and explaining a whole language, and ordinary editors already colour TOML. The price is quotation marks around every rule, and two notations in one file.

Besides the Sliders and named choices of its own file, such as the Slider `rear_share` above, a rule can only ask about a fixed list of facts, such as the width of the street or the Rank. It calculates with `+`, `-`, `*`, `/`, `min` and `max`, and compares and combines with `and`, `or` and `not`. [ADR 0001](0001-the-layout-is-exact-on-every-system.md) rules out sine and power functions. It would allow a square root and rounding, which are left out only because no rule so far needs them, and can be added later.

A rule for Placement or Buildings whose parts do not fit is skipped and the next one is tried, so the last rule of a list, like `Court` above, is the Rule File's own answer for awkward land. If even that does not fit, the land stays green or the wall plain, so a Settlement always gets finished. This does not replace the choice in [ADR 0004](0004-fixed-steps-with-grammars-from-placement-down.md): when a Block is cut into Lots, `leftover` in the Rule File still says whether land that is left over stays green, joins the neighbouring Lot or is cut in a simple standard way.

## Considered Options

- **Plain data only**: one notation, and nothing of our own to read, but every condition and every cut becomes a nested table.
- **A language of its own**: the closest runner-up and the best to read. It needs a reader for the whole file, and no editor knows it.
- **Free questions about anything in the Settlement**: more powerful, but one building could then depend on another, against [ADR 0004](0004-fixed-steps-with-grammars-from-placement-down.md).
- **One Rule File per Region**: a Region changes only some values, so most of each file would be a copy.

## Consequences

- A new fact needs a change in C++.
- An error inside a rule has to name the line in the file, so our reader keeps track of where each text starts.
- The name of a rule starts with a capital letter, as the names of the shapes do. That tells a rule from a misspelt `storeys_at_most`, so the mistake is reported at that key.
- A Slider never goes below 0, and one in percent never above 100, because Sliders stand for lengths and shares. A Slider that moves something to either side would need a change here.
- `format = 1` at the top is a whole number. It goes up only when older files would stop working, and the program then refuses an older file and says what to change. Nothing converts files automatically in v1.
- A District Kind can be based on one other District Kind in the same file. Rule Files share nothing with each other in v1, so a rule that two Eras use is written twice.
