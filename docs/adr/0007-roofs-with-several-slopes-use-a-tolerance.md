# Roofs with several slopes use a tolerance

The code that makes roofs has to know whether two events happen at one time and place, such as two ridges that meet in one point. Where every sloping edge moves at one speed, it decides that exactly from the grid. Where edges have different slopes, as on the roof that is steep at the street, it takes two events as one when they lie within 1e-11 of the outline's size of each other. That is far more than rounding moves them, and far less than anyone can see.

This is an exception to the rule in the [coding conventions](../coding-conventions.md) that geometry is never decided with a tolerance. The exact test relies on edges that move at one speed or not at all, while a slope can be any number above 0. [ADR 0001](0001-the-layout-is-exact-on-every-system.md) still holds in full: the tolerance uses only arithmetic that rounds the same everywhere, so every system gives the same roof, to the last digit.

The same tolerance decides one more thing, for the mansard too: an event that comes just after the height where a slope changes counts as at that height. Otherwise a roof that closes exactly there could end in an upper piece without any area, and be lost.

The exception covers these two questions in `lib/src/Roofs/StraightSkeleton.cpp` and nothing else. The Layout is still decided exactly.

## Considered Options

- **Comparing without a tolerance**: nothing to explain, but events that belong together come apart by a rounding error, and more buildings lose their roof.
- **An exact test for any slope**: a new design, with much larger numbers, for differences nobody can see.
- **Only slopes from a fixed list of fractions**: an exact test would be easier, but the Rule Files could no longer choose slopes freely.

## Consequences

- Two events that really are apart by less than the tolerance become one. `CheckRoof` still checks every roof, and its own tolerances are ten times as large, so such a roof passes. A roof that is wrong is not returned, and the caller takes a simpler one.
- A change to the tolerance can change roofs, so the tests hold how many random outlines get one.
