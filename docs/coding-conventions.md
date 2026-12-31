# Coding conventions

Rules for the C++ code. `.clang-format` owns the layout. `.clang-tidy` checks the names and common mistakes, and `lib/src/.clang-tidy` many of the rules for the library. `typos.toml` holds the spelling. CMake and GDScript follow their own style. Python has the layout and names of [PEP 8](https://peps.python.org/pep-0008/), type hints, double quotes, and lines of up to 100 characters, docstrings included.

## Names

| Kind | Style | Example |
|---|---|---|
| Types, functions, namespaces, enumerators, template parameters | PascalCase | `ThreadPool`, `CreateSettlement()`, `CityGrammar::Detail` |
| Local variables and parameters | camelCase | `blockCount` |
| Data members | `m` + PascalCase | `mWidthM` |
| `constexpr` variables, and `const` ones outside functions | `k` + PascalCase | `kGridLimit` |
| Other variables with static storage | `s` + PascalCase | `sInsideTask` |
| Macros | `CITY_GRAMMAR_` + UPPER_CASE | `CITY_GRAMMAR_ASSERT` |
| C++ files and their folders | PascalCase, after the main type or topic | `lib/src/Basics/RunTasks.hpp` |

- Use the terms of the [glossary](../GLOSSARY.md) word for word, and British spelling (`Colour`, `Neighbours`).
- A new word of the rules, such as a value of `building.part` or the name of a Shape, gets a glossary entry in the same change when it means something narrower here than in everyday speech, as **Bay** does. `garage` and `shed` need none. It needs no ADR just for being new.
- A quantity ends in its unit: `M` for metres, `Gu` for grid units, `S` for seconds, `Ms` for milliseconds, `Px` for pixels (`mWidthM`). A `std::chrono` type already says its unit, so its name needs none. An area puts `Square` before the unit (`mAreaSquareM`). Twice an area starts with `Twice` and ends in the same unit (`mTwiceBlocksSquareGu`).
- A list of the values that a sum or a `Spread` is taken from says `OfEach` (`mTwiceSquareGuOfEachBlock`), so its name can't be mistaken for the sum.
- Places on the ground are `east` and `north`, and heights are `up`. `x`, `y` and `z` are for general maths.
- Names that the standard library or Godot dictates keep their spelling (`begin`, `value_type`, `_ready`).

## Where code goes

- `lib/include/CityGrammar/` holds the public headers, in the namespace `CityGrammar`, included as `<CityGrammar/Log.hpp>`. They include only the standard library and each other. Below version 1.0.0, a change to them may break the code of hosts, without an overload that keeps the old form. Its pull request says what no longer compiles.
- `lib/src/` holds the private code, in `CityGrammar::Detail`, included as `"Basics/Hash.hpp"`. Each folder is a layer, and dependencies go one way ([ADR 0002](adr/0002-one-library-that-knows-nothing-about-its-host.md)). A new folder or public header gets its place in `tools/check_dependencies.py`.
- Helpers that only one `.cpp` file of `lib/src/` uses sit in an unnamed namespace in that file. Where the file defines public functions, that unnamed namespace may stand directly in `CityGrammar` instead of `CityGrammar::Detail`, as in `Basics/ThreadPool.cpp`.
- `cli/` holds the command-line tool, the program `city-grammar` of the target `city-grammar-cli`. It links `city-grammar`, never `city-grammar-internal`, so it sees only the public headers.
- `app/src/` holds the Godot app's C++ extension, in `CityGrammar::App`, the target `city-grammar-app`. It is a thin layer: it calls the library and hands the results to Godot. Like the tool, it sees only the public headers. A Godot class that it uses goes into `app/godot_classes.json`, or its header is missing. `app/godot/` holds the Godot project: scenes, GDScript and the `.uid` files that Godot writes next to them.
- `bench/` holds `city-grammar-bench`, which measures how long the library takes, in `CityGrammar::Bench`. Like the tool, it sees only the public headers. Its list of Settlements is `bench/Settlements.hpp`.
- The headers of a library we use stay in `.cpp` files. godot-cpp's may be in the headers of `app/src/`, because a class for Godot derives from one of its classes.
- A type that all buildings or Lots share, such as `PlacedBuilding`, may have one field that only some of them use. Two or more that belong together go into a struct of their own, held as one `std::optional`, as `CornerLot` is.

## Errors

- A failure that a correct host can meet, such as a bad value in a file, comes back as a `Result`.
- A mistake in the calling code is a `CITY_GRAMMAR_ASSERT(condition, "message")`. It is on in Debug builds and in the preset `linux-sanitizers`.
- Our own code never throws. Public functions are `noexcept`, and one that calls a library that may throw catches everything and returns a `Result`.
- A program's `main` catches every exception, says on stderr what went wrong, and returns an exit code other than 0. A failed `Result` that stops the program ends it the same way.
- Public functions that return something are `[[nodiscard]]`.

## The same Layout on every system

These rules come from [ADR 0001](adr/0001-the-layout-is-exact-on-every-system.md), and cover all code in `lib/src/`.

- Every random value comes from `Hash(seed, StreamId, …)`, never from `<random>`, `rand()` or `std::hash`. Each step has a `StreamId` of its own. New ones go at the end, and none is reused.
- No multiplication and addition are merged into one step, which rounds once instead of twice. `cmake/CompilerSettings.cmake` turns that off for our code, and `cmake/triplets/x64-linux-exact.cmake` for the libraries that vcpkg builds on Linux, Clipper2 above all. A new Linux preset takes that triplet.
- Of `<cmath>`, use only `sqrt` and the exact functions, such as `floor` and `abs`. clang-tidy rejects the others. No `long double`, and no code that depends on the processor.
- At most one argument of a call may change something, such as draw the next random value: compilers evaluate arguments in different orders.
- Every sort and queue has a total order: ties are broken by a stable id, never by an address or a hash table's order.
- The number of tasks comes from the work, never from the number of threads. Results are combined in task order.
- Numbers become text, and text numbers, without the system's language settings: `std::to_chars`, `std::from_chars`, `std::format`.

## Geometry

- Positions in a Layout are `GridPoint`s: whole numbers of grid units, each 1/1024 m, within ±2³⁰ units. Only `MetresToGu`, `GuToMetres`, `TwiceAreaToSquareMetres` and `SquareMetresToTwiceArea` convert, and no other code in `lib/` scales by `kGridUnitsPerMetre`.
- Decide on which side a point lies, or where two lines cross, with the exact functions in `Geometry/Predicates.hpp`, never with a tolerance. There are six exceptions. One is when events coincide on a roof with several slopes ([ADR 0007](adr/0007-roofs-with-several-slopes-use-a-tolerance.md)). The second is the mesh of a building, in `lib/src/Buildings/` and `lib/src/Facades/`: its points are in metres and not on the grid, and meshes only have to match to about 1 mm ([ADR 0001](adr/0001-the-layout-is-exact-on-every-system.md)), so there the sign of a `double` decides. In `lib/src/Buildings/` that is still without a tolerance. In `lib/src/Facades/`, fitting a Shape into its piece, its gable or its side of the roof, and telling whether the ground floor reaches the eaves, may allow for rounding, but only by a named constant: `kLimitRoundingM` for sums of a `double`, and `kFacadeRoundingGu` for corners rounded to the grid. Picking the longest of several walls or ridges there may count lengths as the same up to a small difference that the ticket names, so that the rounding to the grid doesn't decide: the first of them counts, and the difference is a named constant too, such as `kLongerWallM` for the door of a shed. In the same way, a flat face is cut into triangles from another corner than its first only where the smallest of them is `kBetterFanStart` times as large, so that a face that is turned or moved keeps its triangles. The walls on open land in `lib/src/Objects/` are meshes in metres too: whether a wall is mitred where its line turns is decided in `double`s, only with `+ - * /` and `sqrt`, against the named constant `kLeastMitreCosine` and the lengths of its segments. Whether the side of a building is straight allows for the rounding of its points to the grid, but is still decided exactly, in whole numbers (`SidesAlongLines` in `Buildings/Gables.hpp`). The third is the sketch of the Centre, its Main Streets, its lanes, the Main Streets and the outline of a later Phase, how its land and streets keep beside an older road, the cuts through new land and the streets that fill a piece of land in `lib/src/Growth/`: until it is rounded to the grid, its points are in metres and its directions are vectors of `double`s, so there comparing `double`s decides how directions lie to each other, where a lane comes near another street or land it keeps out of, and how large, deep and pointed the Blocks of a piece are, without a tolerance. Only cutting new land into pieces and the Main Streets and outline of a later Phase may use tolerances there, by the named constants that [ADR 0009](adr/0009-streets-are-sketched-in-doubles-and-added-exactly.md) lists. It uses only `+ - * /` and `sqrt`, so it comes out the same on every system. The course of the river and the railway in `lib/src/Growth/` is sketched the same way: comparing `double`s decides which way the railway turns between the Main Streets and how far the first Phase reaches, and thinning their lines may leave out points by the named constants `kCentreLineThinM`, `kRiverLandThinM` and `kRailwayLandThinM` that ADR 0009 lists. Where a lane crosses a street, where the river and the railway cross, whether their land touches the land they keep out of, and everything about points on the grid, the exact functions decide, such as whether Main Streets and lanes meet only at points they share. The fourth is how deep a Block is behind a pair of semi-detached houses, in `lib/src/Lots/`: that is a length in metres along the normal of the front, whose direction isn't on the grid, so where it leaves the Block, and whether a side with Lots lies there, is worked out in `double`s, also only with `+ - * /` and `sqrt`. It may allow for rounding by two named constants, `kLeastDepthM` and `kOppositeWithinM`. The fifth is whether a side of a Block runs straight on past a point where the ends of two streets met, for cutting off its corners in `lib/src/Blocks/`: that allows for the rounding of the point to the grid by the named constant `kStraightSideGu`, and is still decided exactly, in whole numbers. The sixth is which part of an edge of a Lot lies within the rectangle of a building, in `lib/src/Placement/`, to measure how far the building reaches beyond its Lot (`BeyondLandM`): the rectangle lies in the Lot's frame (`LotFrame`), whose directions aren't on the grid, so that is worked out in `double`s, only with `+ - * /`. Whether the building lies on its Lot at all is still decided on the grid.
- Two buildings touch when the gap between them is at most `kRoundingGu`: along a grid axis, 2 grid units still touch and 3 don't.
- A length in metres may be compared with another one or with a limit as `double`s, if it was worked out from points on the grid with only `+ - * /` and `sqrt`, so that every system gets the same result. That holds because no multiplication and addition are merged into one step, as *The same Layout on every system* asks. An example is `kCornerWithinM` in `lib/src/Lots/`. It is compared as it is, without a tolerance of its own, unless one of the exceptions above names one, as `kLongerWallM` and `kLeastDepthM` are. Where the answer is on which side a point lies, or whether two things touch, the rules above hold.
- Directions are vectors, and slopes are ratios, a rise over a run. No angles.
- Clipper2 joins, cuts and offsets polygons, and only `Geometry/Clipper.cpp` calls it. It is built from our own port, `cmake/ports/clipper2`, whose patch keeps crossings at the same point in the order found, because `std::sort` orders them differently on each system ([ADR 0001](adr/0001-the-layout-is-exact-on-every-system.md)). The port also pins Clipper2: a new `builtin-baseline` in `vcpkg.json` leaves its version as it is, so an update is made in the port. One that changes a Layout waits for the next major version. Never use its round joins, which call `sin` and `cos`, nor its triangulator, which is in beta.
- earcut cuts a flat area into triangles, and only `Ground/FlatArea.cpp` calls it. It gets whole grid units from the mesh's zero point, so its `double` products are exact, and `TrianglesCoverArea` checks each result exactly, in whole numbers, because earcut doesn't promise a right one. Where that fails because rings cross by rounding, `Ground/FlatArea.cpp` leads their sides through the points less than a grid unit beside them, decided exactly, and lets `Geometry/Clipper.hpp` resolve the rest. That is for the mesh only: a Layout's rings stay as they are.
- Rings that a Layout keeps are in the canonical form of `Geometry/Rings.hpp`, so the order in which Clipper2 works never shows.

## Tests

- A change in behaviour comes with its tests, in `tests/unit/<Topic>Test.cpp`. Test names are sentences: `TEST(ThreadPool, RunsEveryTaskExactlyOnce)`.
- A regression test uses a small input made by hand that shows the bug. A case picked by its index from a random generator may stand beside it, never alone, because any change to the generator silently changes that case. It may stand alone only where an input made by hand would need a seam that exists just for the test, and only if the test also checks that the case still shows the behaviour, so that such a change fails it.
- The comment of a regression test may say what went wrong before and name the ticket or pull request, as `#234`, where that explains what the test guards. How the cause was found belongs in the commit.
- Random values in test helpers come from `Hash` with a seed, not from `<random>`. Each case, and each attempt at a case, has coordinates of its own, as in `tests/unit/Placement/RandomLots.hpp`: an index such as `(index << 8) + attempt` runs into the draws of the next case. Only the order in which `ShuffledExecutor` runs tasks comes from `<random>`, because no result may depend on it.
- A test that skips its check under some condition also shows that the check ran, for example by counting the cases it checked and expecting enough of them.
- A failed `ASSERT_*` in a helper ends only the helper, not the test. A test that goes on to read what the helper checked calls it inside `ASSERT_NO_FATAL_FAILURE`, so it never reads something that isn't there.
- The command-line tool is tested as a program, by CTest cases in `tests/CMakeLists.txt` that run `tests/cli/CheckTool.cmake`, because only a separate process tells stdout, stderr and the exit code apart. A program of the tests that they trust to check a file, such as `city-grammar-check-export`, has a CTest case beside them that gives it a known mistake.
- Our own code runs for real in tests. Only what the host passes in, the executor and the log sink, has fakes, in `tests/fakes/`.
- A branch that runs only when a library fails because of a bug of our own, such as `AddBlocks` when Clipper2 fails, needs no test and gets no seam for one. It still logs an error or passes the failure on, and the `///` comment of its function says what happens then. The guard around the library, such as `CallClipper`, asserts that the library did not fail, and has a test with a failure. A failure that a valid input or the host can cause has a test.
- Where systems differ, a test says what each one does. A test for one system is enough when the other can't reach the code.
- A tolerance in a check is pinned by tests on both sides of its edge.
- A test has a limit in wall-clock time only when its ticket names one, such as the 0.1 s within which stopped work returns. The limit leaves plenty of room above the time measured in the slowest build that runs the test. A busy computer can hold up any one run, so the shortest of a few tries counts. What the run returned is checked in every try.
- A check we write ourselves has a test with a known mistake that it must reject, as `dependencies.self-test` does.
- Where a check of ours scans text and can't tell whether a mention is a use, it counts as one if the false alarm is easy to avoid. For example, `city-grammar-internal` in the text of a `message()` in `cli/CMakeLists.txt` is a mistake, because the message can use other words.

## Comments

- Each public declaration, and each function in a private header, has a `///` comment: what it does, its units, what it expects and which errors it returns.
- Comments inside the code say why, not what. They name the decision (`ADR 0001`) when there is one.
