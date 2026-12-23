#!/usr/bin/env bash
# Builds the extension on Windows. Call it with MSVC's environment loaded (vcvars64.bat).
set -euo pipefail
ci/fetch.sh https://github.com/ccache/ccache/releases/download/v4.14.4/ccache-4.14.4-windows-x86_64.zip \
    e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e build/ccache
ccache="$(cygpath -m "$PWD")/build/ccache/ccache-4.14.4-windows-x86_64/ccache.exe"
"$ccache" --zero-stats > /dev/null
ci/measure.sh "windows: configure" cmake -S . -B build/win -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER=cl -DCMAKE_CXX_COMPILER_LAUNCHER="$ccache" \
    -DSPIKE_EXTENSION=ON -DSPIKE_TRIMMED=ON -DSPIKE_SCALE_FILES=100
ci/measure.sh "windows: library, test and trimmed extension" cmake --build build/win
ci/measure.sh "windows: 100 generated files" cmake --build build/win --target spike_scale
ctest --test-dir build/win --verbose | grep -E 'checksum|tests passed'
"$ccache" --show-stats
ls -l game/bin
