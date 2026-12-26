City Grammar generates Settlements from rules that differ by Era. It has a build and some general code, and does not generate anything yet.

## Before you work

- Use the terms in [GLOSSARY.md](GLOSSARY.md), in code, issues and documents. Architecture decisions go in `docs/adr/`.
- This repo is public. Never name or link private repos, and never write personal data into files, issues or commits.
- The factory lives in `.github/workflows/agent-*.yml` and `.sandcastle/`. Each workflow says at its top what starts it and what it does.

## Build and test

- `cmake --workflow --preset linux` (or `windows`) configures, builds and runs every test. It needs CMake 4.2, a C++20 compiler, Python, and [vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set to its folder; Linux also needs Ninja and GCC 15.
- After the first time, `cmake --build --preset linux` and `ctest --preset linux` are enough.
- `tools/check.sh` runs every check of this system: formatting, spelling, build, tests, licences and, on Linux, clang-tidy. It needs [typos](https://github.com/crate-ci/typos) (`pipx install typos==1.53.0`, or `pip`). On Linux it also needs Clang 21 with `clang-format-21`, and `clang-tidy-22` with `run-clang-tidy-22`. `git config core.hooksPath tools/hooks` runs it before each commit, as the factory does.
- [docs/coding-conventions.md](docs/coding-conventions.md) has the rules for C++ code. Read it before you write or review any.
- [.github/workflows/build.yml](.github/workflows/build.yml) runs the same on Linux and Windows for every pull request, and checks formatting, spelling and licences. [.github/workflows/script-check.yml](.github/workflows/script-check.yml) checks the workflows and shell scripts, with actionlint and ShellCheck, when a pull request changes them.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues on `ruediger-m/city-grammar`, managed with the `gh` CLI. See [docs/agents/issue-tracker.md](docs/agents/issue-tracker.md).

A pull request says `Closes #n` for the ticket it finishes, or `No ticket`. The review finds the ticket it checks against through that line.

### Domain docs

Single context: one `GLOSSARY.md` and `docs/adr/` at the repo root.

Before you write an ADR, read the others. Where an earlier one covers the same subject and still partly holds, the new ADR links to it and says what still holds. One it replaces whole is deleted, as [ADR-FORMAT.md](.claude/skills/domain-modeling/ADR-FORMAT.md) says.
