City Grammar generates Settlements from rules that differ by Era. It has a build and some general code, and does not generate anything yet.

## Before you work

- Use the terms in [GLOSSARY.md](GLOSSARY.md), in code, issues and documents. Architecture decisions go in `docs/adr/`.
- This repo is public. Never name or link private repos, and never write personal data into files, issues or commits.
- The factory workflows in `.github/workflows/` and `.sandcastle/` still hold steps and prompts from the TypeScript course project they came from. They are switched off until they are adapted to C++.

## Build and test

- `cmake --workflow --preset linux` (or `windows`) configures, builds and runs every test. It needs CMake 4.2, a C++20 compiler, Python, and [vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set to its folder; Linux also needs Ninja and GCC 15.
- After the first time, `cmake --build --preset linux` and `ctest --preset linux` are enough.
- [docs/coding-conventions.md](docs/coding-conventions.md) has the rules for C++ code. Read it before you write or review any.
- [.github/workflows/build.yml](.github/workflows/build.yml) runs the same on Linux and Windows for every pull request, and checks formatting, names and licences.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues on `ruediger-m/city-grammar`, managed with the `gh` CLI. See [docs/agents/issue-tracker.md](docs/agents/issue-tracker.md).

### Domain docs

Single context: one `GLOSSARY.md` and `docs/adr/` at the repo root.
