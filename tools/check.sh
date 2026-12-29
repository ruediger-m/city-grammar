#!/usr/bin/env bash
# Runs every check a change has to pass on this system: formatting, spelling, build, tests, licences,
# and on Linux clang-tidy. The commit hook in tools/hooks/ runs it too. The Godot app has a check of
# its own, `cmake --workflow --preset app`.
#
# GitHub also builds with the sanitizers and on Windows and runs tools/check_glb.py, for every pull
# request, and checks the workflows and shell scripts when they change.
set -euo pipefail
cd "$(dirname "$0")/.."

case "$(uname -s)" in
Linux) preset=linux python=python3 ;;
*) preset=windows python=python ;;
esac

step() { printf '\n== %s\n' "$1"; }

step "Formatting"
clang_format=$(command -v clang-format-21 || command -v clang-format)
git ls-files -z --cached --others --exclude-standard '*.cpp' '*.hpp' |
    while IFS= read -r -d '' file; do [ ! -f "$file" ] || printf '%s\0' "$file"; done |
    xargs -0 "$clang_format" --dry-run --Werror

step "Spelling"
if ! command -v typos >/dev/null; then
    echo "The spell checker is missing. Install it with: pipx install typos==1.53.0 (or pip)" >&2
    exit 1
fi
typos

step "Build"
[ -f "out/build/$preset/CMakeCache.txt" ] || cmake --preset "$preset"
cmake --build --preset "$preset"

step "Tests"
ctest --preset "$preset"

step "Licences of the libraries"
"$python" tools/check_licences.py "out/build/$preset/vcpkg_installed"

if [ "$preset" = linux ]; then
    step "clang-tidy: names, common mistakes and the rules of lib/src/.clang-tidy"
    # clang-tidy needs the commands of a Clang build. Configuring is enough, and picks up new files.
    cmake --preset linux-sanitizers >/dev/null
    run-clang-tidy-22 -clang-tidy-binary "$PWD/tools/clang-tidy.sh" -p out/build/linux-sanitizers -quiet
fi

printf '\nEvery check passed.\n'
