# City Grammar

City Grammar generates believable towns out of editable rules: from a village of 20 buildings, over small towns, to a borough of a bigger city, with up to about 5,000 main buildings. Each building period has rules of its own. The first version plans three: Pre-industrial, Gründerzeit and Contemporary.

It will be a C++ library with a command-line tool and a Godot app that shows the plan and the 3D view, and applies rule changes live.

**Status: planning.** The build and some general code are in place, but nothing is generated yet. The open decisions are tracked on the [map](https://github.com/ruediger-m/city-grammar/issues?q=label%3Awayfinder%3Amap), and the terms are defined in [GLOSSARY.md](GLOSSARY.md).

## Building

You need CMake 4.2 or newer, Python, a C++20 compiler and [vcpkg](https://github.com/microsoft/vcpkg), with the environment variable `VCPKG_ROOT` set to its folder. On Windows that is Visual Studio 2022 or 2026, on Linux GCC 15 and Ninja.

```
cmake --workflow --preset windows
```

This configures, builds and runs all tests. On Linux the preset is `linux`.

## Software factory

Much of City Grammar will be built by agents that start when an issue gets a label, and every pull request is merged by a person. The label `agent:implement` on an issue starts an agent that builds it and opens a pull request, which a second agent then reviews. The workflows that explore tickets and build whole specs, in [.github/workflows/](.github/workflows/), are still the originals from a TypeScript project, so they are switched off until they are adapted to C++.

## Licence

[MIT](LICENSE), except for the parts listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
