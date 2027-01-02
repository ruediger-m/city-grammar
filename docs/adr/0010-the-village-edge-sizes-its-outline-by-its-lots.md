# The village edge sizes its outline by its Lots

Growth corrects the size of a later Phase by an estimate of its Main Buildings. Where a District Kind cuts its Lots by Draws, as `village_edge` does, the estimate cuts the Lots of each try and counts one Main Building for each. So at the village edge a change to `lots` can move the outline of the Phase, its streets and its Blocks. Counting from the street front alone missed the number asked for by up to 38 %, because how many Lots fit there depends on the Draws and on how deep each Block is.

This is an exception to one rule of [ADR 0005](0005-growth-never-changes-what-is-already-there.md), *Outlines do not depend on Lots*. For every other District Kind that rule still holds: of `lots`, its estimate reads only whether the short sides of its Blocks get any. The other three rules of ADR 0005 hold for the village edge too, and no Phase changes what an older one built.

What takes over parts of an earlier Settlement after an edit has to know this: a changed `lots` of such a District Kind, or a changed choice that it names, makes the Phase again from its Growth on.

## Considered Options

- **An estimate without Lots, from the depth of the Blocks and the width of the Draws**: keeps ADR 0005 whole, but it would have to guess what the cut decides, such as which Lots join their neighbour because no house fits.
- **The street front alone**: as for the other District Kinds, and what there was before. Six of 120 Phases missed their number by more than 25 %.
- **Accepting the misses**: the worst Phase made little more than 60 % of the Main Buildings it was asked for.
