# The Layout is exact on every system

The same seed, settings and Rule Files give the same Layout on Windows and on Linux, to the last digit. A Layout is made of yes-or-no choices, so one tiny rounding difference can move a street and change everything built after it. The pictures the factory makes on Linux would then not show the Settlement the owner sees on Windows. Buildings in 3D only have to match to about 1 mm, because nobody can see a smaller difference.

Four rules make this hold:

- **An integer grid.** Layout coordinates are whole numbers of 1/1024 m, within ±2³⁰ of them. Questions such as "is this point left of that line?" then have exact answers.
- **Only arithmetic that rounds the same everywhere.** Generation code, 3D included, uses `+`, `−`, `×`, `÷`, the square root and exact functions such as rounding. It never uses `sin`, `cos`, `atan2`, `exp`, `pow` or their relatives, whose last digits differ between systems. Directions are vectors, and slopes are a rise over a run.
- **Our own random numbers.** Every random value is a hash of the seed and what it is for. The standard library's random distributions differ between compilers.
- **A fixed order.** No result depends on threads, memory addresses, the order of a hash table, or how a sort treats equal items.

## Considered Options

- **Exact only on the same system**: free choice of maths, but the owner and the factory could look at different Settlements for the same seed, and a stored example could be checked on one system only.
- **Everything exact, every 3D triangle included**: much more work, for differences nobody can see.
- **The Layout equal within a tolerance**: small differences don't stay small, because the next street builds on the last one.

## Consequences

- The Rule File language can only offer functions that round the same everywhere, so it has no sine or power function.
- A library that helps to make the Layout is pinned to one version. An update that changes a Layout has to wait for the next major version.
- A library that helps to make the Layout is built with the same rounding as our own code: no multiplication and addition merged into one step.
- The checks compare example Settlements exactly on both systems.
- From 1.0.0 on, this also holds between versions with the same first number ([ADR 0008](0008-a-settlement-file-keeps-its-layout.md)).
