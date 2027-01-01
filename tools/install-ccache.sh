#!/usr/bin/env bash
# Installs the compiler cache, ccache, on a machine of GitHub's, and puts it on the PATH of the steps
# that follow. .github/workflows/build.yml and .github/actions/factory-setup run it: both need the
# same version, because the second reads the cache that the first fills.
set -euo pipefail

# The sums are those that the release gives for its files.
version=4.14.4
if [ "$RUNNER_OS" = Windows ]; then
    name="ccache-$version-windows-x86_64.zip" program=ccache.exe
    sha256=e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e
else
    name="ccache-$version-linux-x86_64-glibc.tar.xz" program=ccache
    sha256=dbc51b98cf6813a9c46b410d1859a010043a20e161f762e483079f87af6f34ba
fi

folder="$RUNNER_TEMP/ccache"
mkdir "$folder"
cd "$folder"
curl -sSfL --retry 3 -o "$name" "https://github.com/ccache/ccache/releases/download/v$version/$name"
echo "$sha256 *$name" | sha256sum --check
if [ "$RUNNER_OS" = Windows ]; then
    7z e -y -bso0 -bsp0 -r "$name" "$program"
    # Under the compiler's name, it takes the compiler's place in Visual Studio's build.
    mkdir cl
    cp ccache.exe cl/cl.exe
else
    tar -xJf "$name" --strip-components=1 "${name%.tar.xz}/$program"
fi
"./$program" --version
echo "$folder" >> "$GITHUB_PATH"
