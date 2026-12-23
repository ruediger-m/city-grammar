#!/usr/bin/env bash
# fetch.sh <url> <sha256> <folder>: downloads an official release file, checks it and unpacks it.
set -euo pipefail
file="$(mktemp -d)/${1##*/}"
curl -fsSL --retry 3 -o "$file" "$1"
echo "$2  $file" | sha256sum -c - > /dev/null
mkdir -p "$3"
case "$file" in
    *.zip) 7z x -y -bso0 -bsp0 -o"$3" "$file" ;; # the Windows image has no unzip
    *) tar -xf "$file" -C "$3" --strip-components=1 ;;
esac
