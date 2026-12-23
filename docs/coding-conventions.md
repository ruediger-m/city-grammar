# Coding conventions

Rules for the C++ code. `.clang-format` owns the layout, and `.clang-tidy` checks the names. CMake, GDScript and Python follow their own style.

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
- A quantity ends in its unit: `M` for metres, `Ms` for milliseconds, `Px` for pixels (`mWidthM`).
- Places on the ground are `east` and `north`, and heights are `up`. `x`, `y` and `z` are for general maths.
- Names that the standard library or Godot dictates keep their spelling (`begin`, `value_type`, `_ready`).

## Where code goes

- `lib/include/CityGrammar/` holds the public headers, in the namespace `CityGrammar`, included as `<CityGrammar/Log.hpp>`. They include only the standard library and each other.
- `lib/src/` holds the private code, in `CityGrammar::Detail`, included as `"Basics/Hash.hpp"`. Each folder is a layer, and dependencies go one way ([ADR 0002](adr/0002-one-library-that-knows-nothing-about-its-host.md)). A new folder or public header gets its place in `tools/check_dependencies.py`.
- The headers of a library we use stay in `.cpp` files.

## Errors

- A failure that a correct host can meet, such as a bad value in a file, comes back as a `Result`.
- A mistake in the calling code is a `CITY_GRAMMAR_ASSERT(condition, "message")`. It is on in Debug builds and in the preset `linux-sanitizers`.
- Our own code never throws. Public functions are `noexcept`, and one that calls a library that may throw catches everything and returns a `Result`.
- Public functions that return something are `[[nodiscard]]`.

## The same Layout on every system

These rules come from [ADR 0001](adr/0001-the-layout-is-exact-on-every-system.md), and cover all code in `lib/src/`.

- Every random value comes from `Hash(seed, StreamId, …)`, never from `<random>`, `rand()` or `std::hash`. Each step has a `StreamId` of its own. New ones go at the end, and none is reused.
- Of `<cmath>`, use only `sqrt` and the exact functions, such as `floor` and `abs`. clang-tidy rejects the others. No `long double`, and no code that depends on the processor.
- Every sort and queue has a total order: ties are broken by a stable id, never by an address or a hash table's order.
- The number of tasks comes from the work, never from the number of threads. Results are combined in task order.
- Numbers become text, and text numbers, without the system's language settings: `std::to_chars`, `std::from_chars`, `std::format`.

## Tests

- A change in behaviour comes with its tests, in `tests/unit/<Topic>Test.cpp`. Test names are sentences: `TEST(ThreadPool, RunsEveryTaskExactlyOnce)`.
- Our own code runs for real in tests. Only what the host passes in, the executor and the log sink, has fakes, in `tests/fakes/`.

## Comments

- Each public declaration, and each function in a private header, has a `///` comment: what it does, its units, what it expects and which errors it returns.
- Comments inside the code say why, not what. They name the decision (`ADR 0001`) when there is one.
