#!/usr/bin/env bash
# Temporary, for .github/workflows/measure-builds.yml.
set -uo pipefail
what=$1 preset=$2
heavy='CutBlockCorners.CutsTheCornersOfRandomPieces*:SlantedLotLines/RandomPiecesOfKind.*/rows:LinesInLayout.VillagesOf150*:RiverAndRailway.LinesAndTheirLand*:Lots.LeavesNoLotAway*:Part/PhaseAmenitiesOnPieces.*/6'
timed() { local n=$1 s=$SECONDS; shift; "$@" >"$RUNNER_TEMP/$n.txt" 2>&1; local e=$?; echo "MEASURED $n: $((SECONDS - s)) s, exit $e"; [ $e = 0 ] || tail -30 "$RUNNER_TEMP/$n.txt"; }
configure() { local d=$1; shift; cmake --preset "$preset" -B "$d" "$@" >"$RUNNER_TEMP/c.txt" 2>&1 || tail -30 "$RUNNER_TEMP/c.txt"; }
slowest() { sort -k2n "$1/.ninja_log" | awk -F'\t' '!/^#/{print ($2-$1)/1000, $4}' | sort -rn | head -"$2"; }
alone() { # each heavy test by itself: wall and CPU seconds
    local exe=$1/tests/city-grammar-tests f IFS=:
    for f in $heavy; do
        printf 'ALONE %s %s: ' "$1" "$f"
        ( TIMEFORMAT='wall %R user %U'; time "$exe" --gtest_filter="$f" >/dev/null 2>&1 ) 2>&1
    done
}
lscpu 2>/dev/null | grep 'Model name'; nproc
case $what in
sanitizer-debug-info)
    configure out/g; timed build-g cmake --build out/g
    slowest out/g 45
    configure out/g1 '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O1 -gline-tables-only'; timed build-line-tables cmake --build out/g1
    du -sh out/g out/g1; ls -la out/g/tests/city-grammar-tests out/g1/tests/city-grammar-tests
    sudo apt-get install -y linux-tools-azure linux-tools-common >/dev/null 2>&1
    sudo sysctl -w kernel.perf_event_paranoid=-1 kernel.kptr_restrict=0 >/dev/null
    IFS=:; i=0
    for f in $heavy; do
        i=$((i + 1))
        timeout -s INT 40 perf record -e cpu-clock -F 199 -g -o "$RUNNER_TEMP/p$i" out/g/tests/city-grammar-tests --gtest_filter="$f" >/dev/null 2>&1
        echo "PERF self $f"; perf report -i "$RUNNER_TEMP/p$i" --no-children -g none --percent-limit 1.2 --stdio 2>/dev/null | grep -v '^#' | grep . | cut -c1-170 | head -22
        echo "PERF with callees $f"; perf report -i "$RUNNER_TEMP/p$i" --children -g none --percent-limit 4 --stdio 2>/dev/null | grep -v '^#' | grep . | grep CityGrammar | cut -c1-190 | head -40
    done
    ;;
sanitizer-ccache)
    sudo apt-get install -y ccache >/dev/null 2>&1; ccache --version | head -1
    export CCACHE_DIR=$RUNNER_TEMP/ccache CCACHE_COMPILERCHECK=content CCACHE_BASEDIR=$PWD
    configure out/a -DCMAKE_CXX_COMPILER_LAUNCHER=ccache; timed ccache-empty cmake --build out/a
    ccache -s; du -sh "$CCACHE_DIR"
    rm -rf out/a; configure out/a -DCMAKE_CXX_COMPILER_LAUNCHER=ccache; timed ccache-full cmake --build out/a
    ccache -s
    timed tests-of-8 ctest --test-dir out/a -j 8
    ;;
sanitizer-optimise)
    configure out/o1; timed build-o1 cmake --build out/o1 --target city-grammar-tests
    alone out/o1
    configure out/o2 '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -g'; timed build-o2 cmake --build out/o2 --target city-grammar-tests
    alone out/o2
    ;;
windows-build)
    configure out/a; timed build-as-now cmake --build out/a --config Release
    configure out/b '-DCMAKE_VS_GLOBALS=UseMultiToolTask=true;EnforceProcessCountAcrossBuilds=true'
    timed build-parallel cmake --build out/b --config Release --parallel
    ;;
sanitizer-options)
    configure out/a '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O1 -gline-tables-only'; timed build cmake --build out/a --target city-grammar-tests
    some='Part/PhaseAmenitiesOnPieces.*/0:Lots.CutsNetsOneToTen*:PhaseOutline.GivesTheLand*:FillLand.FillsRandomLands*:HostQuestions.*'
    TIMEFORMAT='wall %R user %U sys %S'
    for o in default malloc_context_size=10 malloc_context_size=5 malloc_context_size=1 quarantine_size_mb=64 quarantine_size_mb=16 \
        max_malloc_fill_size=0 malloc_context_size=5:quarantine_size_mb=64 thread_local_quarantine_size_kb=8192 detect_leaks=0 default; do
        printf 'ALONE %s: ' "$o"
        time ASAN_OPTIONS=${o/default/} out/a/tests/city-grammar-tests --gtest_filter="$some" >/dev/null 2>&1
    done 2>&1
    ;;
windows-ccache)
    curl -sSfL --retry 3 -o "$RUNNER_TEMP/ccache.zip" https://github.com/ccache/ccache/releases/download/v4.14.4/ccache-4.14.4-windows-x86_64.zip
    echo "e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e *$RUNNER_TEMP/ccache.zip" | sha256sum --check
    7z l "$RUNNER_TEMP/ccache.zip" | grep -i exe
    7z e -y -bso0 -bsp0 -r -o"$(cygpath -w "$RUNNER_TEMP/ccache-bin")" "$(cygpath -w "$RUNNER_TEMP/ccache.zip")" ccache.exe
    ls "$RUNNER_TEMP/ccache-bin" || exit 1
    ccache=$RUNNER_TEMP/ccache-bin/ccache.exe; cp "$ccache" "$RUNNER_TEMP/ccache-bin/cl.exe"; "$ccache" --version | head -1
    export CCACHE_DIR="$(cygpath -m "$RUNNER_TEMP")/ccache" CCACHE_COMPILERCHECK=content CCACHE_BASEDIR="$(cygpath -m "$PWD")"
    globals="-DCMAKE_VS_GLOBALS=CLToolExe=cl.exe;CLToolPath=$(cygpath -w "$RUNNER_TEMP/ccache-bin");TrackFileAccess=false;UseMultiToolTask=true;EnforceProcessCountAcrossBuilds=true"
    configure out/a "$globals"; timed ccache-empty cmake --build out/a --config Release --parallel
    "$ccache" -s -v; du -sh "$CCACHE_DIR"
    rm -rf out/a; configure out/a "$globals"; timed ccache-full cmake --build out/a --config Release --parallel
    "$ccache" -s -v
    ;;
windows-pch)
    cat > "$RUNNER_TEMP/pch.cmake" <<'C'
cmake_language(DEFER CALL city_grammar_pch)
function(city_grammar_pch)
    set(std <cstdint> <vector> <cstddef> <optional> <string> <algorithm> <string_view> <span> <utility> <array> <cmath> <format> <variant> <map>)
    target_precompile_headers(city-grammar PRIVATE ${std})
    target_precompile_headers(city-grammar-tests PRIVATE ${std} <gtest/gtest.h>)
endfunction()
C
    configure out/b "-DCMAKE_PROJECT_INCLUDE=$RUNNER_TEMP/pch.cmake"; timed build-pch cmake --build out/b --config Release
    configure out/a; timed build-as-now cmake --build out/a --config Release
    ;;
windows-tests)
    cmake --preset "$preset" >/dev/null 2>&1; timed build cmake --build --preset "$preset"
    for j in 4 8; do timed "tests-of-$j" ctest --preset "$preset" -j "$j"; done
    timed tests-all-at-once ctest --preset "$preset"
    ;;
esac
