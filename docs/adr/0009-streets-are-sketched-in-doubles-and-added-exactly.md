# Streets are sketched in doubles and added exactly

Growth sketches the Centre, its Main Streets and its lanes in metres, with directions as vectors of `double`s, and rounds each street to the grid once it is laid out. A lane feels its way: it bends, keeps its distance from other streets, and looks for one to join. None of this has an exact answer to protect, because a lane that turns off a millimetre earlier is just as good. So comparing `double`s decides it, without a tolerance.

This is an exception to the rule in the [coding conventions](../coding-conventions.md) that geometry is decided exactly. In `lib/src/Growth/`, `double`s may decide only:

- how directions lie to each other;
- how near a lane or a link comes to a street, a junction or land it keeps out of, such as the churchyard;
- which street or open end a lane is linked to.

Where a lane crosses a street is decided exactly, on the grid. So is whether a street may be added at all: `StreetNet::TryAdd` takes it only when it meets the others at points that both hold. A wrong guess in the sketch can cost a lane, but never makes a mistake in the Layout.

[ADR 0001](0001-the-layout-is-exact-on-every-system.md) still holds in full: the sketch uses only `+ - * /` and the square root, which round the same everywhere, so every system sketches the same streets.

## Considered Options

- **Sketching on the grid**: no exception to explain, but each step of a lane would be rounded, and each distance would need whole numbers with a square root, for differences nobody can see.
- **Deciding crossings in `double`s too**: we had this. The exact test costs nothing and changed no Layout, so the exception stays smaller.
