City Grammar generates Settlements from rules that differ by Era. The library makes a Settlement of several Phases and draws its Plan: it starts with a Pre-industrial Phase, a village or an old town centre, or with a first Phase of the Gründerzeit or the Contemporary Era, round a square at the Centre or, for the village edge, along one Main Street through it, and later Phases of the Gründerzeit, or of the village edge, grow round it. The command-line tool offers that with `city-grammar generate`, with a `--phase` for each Phase, and the app makes and shows it in its window.

## Before you work

- Use the terms in [GLOSSARY.md](GLOSSARY.md), in code, issues and documents. Architecture decisions go in `docs/adr/`.
- This repo is public. Never name or link private repos, and never write personal data into files, issues or commits.
- The factory lives in `.github/workflows/agent-*.yml` and `.sandcastle/`. Each workflow says at its top what starts it and what it does.

## Build and test

- `cmake --workflow --preset linux` (or `windows`) configures, builds and runs every test. It needs CMake 4.2, a C++20 compiler, Python, and [vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set to its folder; Linux also needs Ninja and GCC 15.
- `cmake --workflow --preset app` builds the Godot app, on Windows only, and tests it: it operates the window, compares its Plan with the library's, closes it while it works, takes pictures of it at three sizes, and packs it. It needs the standard edition of [Godot 4.7.2](https://github.com/godotengine/godot/releases/tag/4.7.2-stable), without .NET, and `GODOT` set to the path of its program. The pictures are `out/build/app/app-*.png`. To start the app afterwards, run `& $env:GODOT --path app/godot` in PowerShell, or add `--editor` to open the project in Godot. Close Godot before you build again, because it keeps the extension's file open.
- `cmake --workflow --preset app-pack` packs the app to try it out on another Windows PC, which needs neither Godot nor Visual Studio nor this repo. Copy the folder `out/build/app/pack/City Grammar`, or the zip file next to it, and start `City Grammar.exe` in it. Only `City Grammar.pck` and `city-grammar-app.dll` change from one version to the next. This is not the release build.
- After the first time, `cmake --build --preset linux` and `ctest --preset linux` are enough.
- `city-grammar-bench`, built with the tests but not one of them, says how long making a Settlement and each export take, and how much memory they need. [bench/README.md](bench/README.md) says how to run it and compare two runs.
- `tools/check.sh` runs every check of this system except the app's: formatting, spelling, build, tests, licences and, on Linux, clang-tidy. It needs [typos](https://github.com/crate-ci/typos) (`pipx install typos==1.53.0`, or `pip`). On Linux it also needs Clang 21 with `clang-format-21`, and `clang-tidy-22` with `run-clang-tidy-22`. `git config core.hooksPath tools/hooks` runs it before each commit, as the factory does.
- [docs/rule-files.md](docs/rule-files.md), the guide to Rule Files, has every name of the language, and a test (`RuleFileGuide`) fails when a name is missing or an example is wrong. [docs/rule-file-prompt.md](docs/rule-file-prompt.md) is made from it, `tools/rule-file-prompt-template.md` and `rules/pre_industrial.toml`: after a change to any of them, run `python tools/make_rule_file_prompt.py`, or `ctest` fails.
- [docs/coding-conventions.md](docs/coding-conventions.md) has the rules for C++ code. Read it before you write or review any.
- [.github/workflows/build.yml](.github/workflows/build.yml) runs the same on Linux and Windows for every pull request, and checks formatting, spelling and licences. It keeps compiled files between runs with [ccache](https://ccache.dev), and splits the tests of `linux-sanitizers` and `windows-release` over several machines, each named after its part, such as `linux-sanitizers (1 of 3)`. On Linux it also runs `tools/check_glb.py`: the official [glTF checker](https://github.com/KhronosGroup/glTF-Validator) goes over the file that each `city-grammar-*-glb` program of the tests writes, and anything it finds fails, unless the script gives a reason to accept it. [.github/workflows/app.yml](.github/workflows/app.yml) builds and tests the app on Windows when a pull request changes it or what it is built from, and keeps the pictures as `app-screenshots`. [.github/workflows/script-check.yml](.github/workflows/script-check.yml) checks the workflows and shell scripts, with actionlint and ShellCheck, when a pull request changes them.
- [.github/workflows/nightly.yml](.github/workflows/nightly.yml) checks 2,000 Settlements each night, and measures three sizes and the limits of example 6. Its top says how to read a red night. The program behind it, `city-grammar-settlement-checks`, is built with the tests but isn't one of them. Run it by hand to see what a change to Growth, Lots or Placement does to more Settlements than the list of 200: it can move a mistake onto another seed.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues on `ruediger-m/city-grammar`, managed with the `gh` CLI. See [docs/agents/issue-tracker.md](docs/agents/issue-tracker.md).

A pull request says `Closes #n` for the ticket it finishes, or starts a line with `No ticket`, alone or with a full stop or colon and a reason after it. The review finds the ticket it checks against through that line, and a `No ticket` line wins over any `Closes #n` in the text.

Before a pull request is merged, every change request and comment on it has an answer: the commit that settles it, or the decision and its reason. Answer an inline comment in its thread and resolve the thread. Answer the review's verdict, and any other comment without a thread, in a new comment that goes through each open point.

### Domain docs

Single context: one `GLOSSARY.md` and `docs/adr/` at the repo root.

Before you write an ADR, read the others. Where an earlier one covers the same subject and still partly holds, the new ADR links to it and says what still holds. One it replaces whole is deleted, as [ADR-FORMAT.md](.claude/skills/domain-modeling/ADR-FORMAT.md) says.
