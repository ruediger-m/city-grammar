# City Grammar

City Grammar generates believable towns out of editable rules: from a village of 20 buildings, over small towns, to a borough of a bigger city, with up to about 5,000 main buildings. Each building period has rules of its own. The first version plans three: Pre-industrial, Gründerzeit and Contemporary.

It will be a C++ library with a command-line tool and a Godot app that shows the plan and the 3D view, and applies rule changes live.

**Status: early.** The library makes Settlements of several Phases, Pre-industrial and Gründerzeit, and draws their plans: a village or an old town centre, or a Gründerzeit town round a square, with later Phases of the Gründerzeit, or new houses at a village's edge, grown round it. The command-line tool offers that, and the app shows it in the plan and in 3D. The open decisions are tracked on the [map](https://github.com/ruediger-m/city-grammar/issues?q=label%3Awayfinder%3Amap), and the terms are defined in [GLOSSARY.md](GLOSSARY.md).

[docs/rule-files.md](docs/rule-files.md) is the guide to Rule Files, for people who want to change one or write their own, and [docs/rule-file-prompt.md](docs/rule-file-prompt.md) a prompt that has an AI agent write one.

## Building

You need CMake 4.2 or newer, Python, a C++20 compiler and [vcpkg](https://github.com/microsoft/vcpkg), with the environment variable `VCPKG_ROOT` set to its folder. On Windows that is Visual Studio 2022 or 2026, on Linux GCC 15 and Ninja.

```
cmake --workflow --preset windows
```

This configures, builds and runs all tests. On Linux the preset is `linux`.

The command-line tool is then `out/build/windows/cli/Debug/city-grammar.exe` (on Linux, `out/build/linux/cli/city-grammar`). It makes a village of 150 Main Buildings and draws its Plan with

```
city-grammar generate --era Pre-industrial --main-buildings 150 --seed 1 --png village.png
```

One run can write every export beside the others: `--png village.png` and `--svg village.svg` the Plan, `--map village.html` a Map to print, with a legend and a scale bar, and `--glb village.glb` the Settlement in 3D, for Blender or Godot. The option says what a file is, whatever its name ends in. `--style` colours the Plan and the Map `coloured`, the default, as a `black_plan` or `by_era`, and `--no-scale-bar` leaves the scale bar out of the Plan. The exports of a Borough show its Surroundings, the pale streets, Blocks and buildings beyond its edge, unless `--no-surroundings` leaves them out. The Map takes a `--title`, which is the kind of place, such as `Village`, without one, and a `--paper` from `A4` to `A0`, `A3` by default. `--detail simpler`, `walls_and_roofs` or `full` says how much each building of the GLB file shows. Each file holds the values that say how the Settlement was made, such as its seed, and never a path.

`--phase "Pre-industrial:130:grown_town:small_town"` asks for an old town centre instead, with a District Kind and a Rank. `--phase` stands once for each Phase, oldest first: `--phase "Pre-industrial:130:grown_town:small_town" --phase Gründerzeit:900` grows a Gründerzeit town round the old centre, and `--phase Gründerzeit:150` alone starts the Settlement in the Gründerzeit. `--rules <file>` uses a Rule File of your own, and `city-grammar generate --help` lists the rest. `--save town.citygrammar` keeps the Settlement in a Settlement File, with your Rule File in it, and `--open town.citygrammar` makes it again.

`city-grammar presets` lists the Presets, ready-made Settlements to start from, and `--preset "Village round a green"` makes one in place of the settings. Those with a river or a railway can't be made yet, and the tool says so.

`city-grammar rules` lists the Rule Files that ship and `city-grammar rules gruenderzeit` prints one, to start your own from. `city-grammar check my_era.toml` says whether a Settlement can be made with your Rule File, or where its first mistake is.

The Godot app builds on Windows only, with the preset `app`. It makes a Settlement from its settings and shows the plan and the 3D view; its rules can only be read so far. [AGENTS.md](AGENTS.md#build-and-test) says what it needs and how to start it.

## Software factory

Much of City Grammar will be built by agents that start when an issue gets a label, and every pull request is merged by a person. The label `agent:implement` on an issue starts an agent that builds it and opens a pull request, which a second agent then reviews. `agent:implement-spec` on a spec cuts it into tickets and has them built one at a time: merging the pull request of one starts the next. `agent:explore` sends an agent ahead that only reads: it checks tickets against the code, and hands those that need no decision, and wait for no open issue, to the implementer. The workflows are in [.github/workflows/](.github/workflows/).

## Licence

[MIT](LICENSE), except for the parts listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
