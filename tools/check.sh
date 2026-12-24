#!/usr/bin/env bash
# Runs every check a change has to pass on this system: formatting, build, tests, licences, and on
# Linux the names and the banned maths functions. The commit hook in tools/hooks/ runs it too.
#
# GitHub also builds with the sanitizers and on Windows, for every pull request.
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

step "Build"
[ -f "out/build/$preset/CMakeCache.txt" ] || cmake --preset "$preset"
cmake --build --preset "$preset"

step "Tests"
ctest --preset "$preset"

step "Licences of the libraries"
"$python" tools/check_licences.py "out/build/$preset/vcpkg_installed"

if [ "$preset" = linux ]; then
    step "Names and banned maths functions"
    # clang-tidy needs the commands of a Clang build. Configuring is enough, and picks up new files.
    cmake --preset linux-sanitizers >/dev/null
    run-clang-tidy-21 -clang-tidy-binary clang-tidy-21 -p out/build/linux-sanitizers -quiet
fi

printf '\nEvery check passed.\n'
