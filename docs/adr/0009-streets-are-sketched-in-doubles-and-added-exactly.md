# Streets are sketched in doubles and added exactly

Growth sketches the Centre, its Main Streets and its lanes in metres, with directions as vectors of `double`s, and rounds each street to the grid once it is laid out. A lane feels its way: it bends, keeps its distance from other streets, and looks for one to join. None of this has an exact answer to protect, because a lane that turns off a millimetre earlier is just as good. So comparing `double`s decides it, without a tolerance.

The techniques that fill one convex piece of land with streets, `grids_between_main_streets`, `cut_in_two` and `plain_rows`, sketch the piece the same way: its streets, and the land of the Blocks between them.

New land of a later Phase is sketched the same way before there is a piece: `FillLand` cuts it into convex pieces and shares them out among the District Kinds. So is the land itself: `PlanMainStreets` lets the Main Streets run on beyond the old edge and adds those the gaps need, and `OutlinePhase` works out how far the Phase grows on each side and where the border street runs.

This is an exception to the rule in the [coding conventions](../coding-conventions.md) that geometry is decided exactly. In `lib/src/Growth/`, `double`s may decide only:

- how directions lie to each other;
- how near a lane or a link comes to a street, a junction or land it keeps out of, such as the churchyard;
- which street or open end a lane is linked to;
- how large and how deep the Blocks in the sketch of a piece are, and how pointed. This decides which of its streets are laid out, and which way the long side of its Blocks runs;
- how new land is cut and shared out: which way a cut runs and which edge it reaches, how large, how deep and how long the parts are, and which of them lie next to each other;
- where the Main Streets of a later Phase leave the old edge and run on, how wide the gaps between them are and what fills them, and how far the Phase reaches on each side, which sides it takes and how deep they are;
- how the new land and streets of a later Phase keep beside an older road through the fields, which can't take new points ([ADR 0005](0005-growth-never-changes-what-is-already-there.md)): which segment of the road is nearest, on which side of it the land lies, where an edge or a street that ends on the road first lies `kShortOfOlderM` off it, and which end of a street beside it lies further out.

Only the cutting of new land and the Main Streets and outline of a later Phase may use tolerances, each a named constant, in metres unless it says otherwise: `kSlightCornerM` for an inward corner so slight that no street cuts there, `kEndAtPointM` and `kAcrossEndAtPointM` for a cut that ends so near a point of the ring that it ends at that point, `kLeastCutM` for the shortest cut, and `kNeighboursM` for how much of a cut two parts share to be neighbours; `kEndsAtEdgeM` for an older street that ends at the old edge, `kLeavesOldEdgeM` for how near where it starts a Main Street may still cross the old edge, `kSameExitM` for two older Main Streets that are one road, and for a fork that starts on the road it parts from and so isn't one with it, `kForkClearM` and `kForkKeepsOffM` for how far a fork keeps from the old edge, `kForkWithinReachM` for how far inside the reach a fork parts, `kForksApartM` for how far apart two forks of the same Main Street part on the two sides of a gap, `kLedOnM` for how far an older street is led on to the border street, and `kOutsideBorderM` for how far the edge stays outside it. Three are not in metres: `kSameGapDot`, the dot product above which the middles of two gaps are one gap, `kOppositeSum`, how short the sum of two directions is for them to count as opposite, and `kLandWithin`, the share by which the land of a later Phase may differ from the land asked for before no size gives it. They pick between Layouts that are all right. `kShortOfOlderM`, in metres, is not a tolerance but how far beside an older road the new land ends. The place where an edge gets that far off is found by halving a segment `kWalkSteps` times, and is a point on the grid from then on. Whether a part is a simple polygon, and whether its corners turn left, is decided exactly, and so is whether an edge of a later Phase meets the border street.

Once the sketch is on the grid, `kRoundingGu`, 2 grid units, says what rounding may have left there. It is the same measure by which `CheckLayout` tells rounding from a mistake, and it is compared in whole numbers. In `lib/src/Growth/` it may decide only:

- whether two points next to each other were meant as one, no more than that apart on each axis (`WithinRounding`): two on a street of a later Phase become one point (`MergeNearPoints`), and a hair on the outline of a District or a green goes (`SeparateAreas`);
- whether a cut through new land may start beside an inward corner instead of at it, where the ring folds within rounding and no cut from a corner divides the land (`LandSketch::MakeConvex`);
- whether a point lies on a segment it was rounded onto: one of the border street on the last segment of an older street that ends beyond it (`OutlinePhase`), and the end of an older street on an edge of new land (`FillLand`);
- whether a street that ends on the real edge of a piece ends at a point of that edge (`FillLand`).

It never says that two streets meet: that still takes a point that both hold.

The river and the railway are sketched the same way before the first street beside them (`Growth/RiverAndRailway.hpp`): their points in metres, with directions as vectors of `double`s. There, `double`s decide which way the railway turns between the Main Streets, how far the first Phase reaches in the river's direction, and where the corners are cut off. Thinning a line uses tolerances, each a named constant in metres: `kCentreLineThinM` for the centre line, and `kRiverLandThinM` and `kRailwayLandThinM` for the line that the edge of their land follows, so that the Blocks there get long straight sides. A point that lies no farther than that from the straight line between the points kept around it is left out. Beside the river, `double`s also decide how large the first Phase grows: Growth compares the street front left on the Centre's side with the one asked for, and lays out the Phase again for a larger one. It stops at the tolerance `kRiverFrontWithin`, the share by which the street front left may differ from the one asked for, which, like `kLandWithin`, picks between Layouts that are all right. Whether a line's land touches the land it keeps out of, its edges meeting included, and where the river and the railway cross, is decided exactly, on the grid, and so is which side of a line a part of the land lies on. That no line crosses itself, the tests check exactly, over many seeds.

Where a lane crosses a street is decided exactly, on the grid. So is whether a street may be added at all: `StreetNet::TryAdd` takes it only when it meets the others at points that both hold. A wrong guess in the sketch can cost a lane, but never makes a mistake in the Layout.

In a piece, the point where two streets meet is worked out once, from their two lines, so both hold the same grid point. The limits for the Blocks of a grid are sketched a little stricter than they are, so that the Blocks still keep to them after rounding to the grid. Tests check both on the grid, over random pieces.

[ADR 0001](0001-the-layout-is-exact-on-every-system.md) still holds in full: the sketch uses only `+ - * /` and the square root, which round the same everywhere, so every system sketches the same streets.

## Considered Options

- **Sketching on the grid**: no exception to explain, but each step of a lane would be rounded, and each distance would need whole numbers with a square root, for differences nobody can see.
- **Deciding the sizes of a piece's Blocks on the grid**: each street would have to be rounded before the next one is planned, to protect limits that are round numbers themselves. A little more in the sketch does the same.
- **Deciding crossings in `double`s too**: we had this. The exact test costs nothing and changed no Layout, so the exception stays smaller.
