#!/usr/bin/env bash
# shoot.sh <godot> <name> <houses> <frames> <times> [godot options...]
# TOWN_OPTIONS holds extra options for main.gd.
# Takes the same screenshot <times> times and reports the timings and how many distinct pictures came out.
set -uo pipefail
godot="$1"; name="$2"; houses="$3"; frames="$4"; times="$5"; shift 5
mkdir -p shots
failed=0
here="$PWD"
if command -v cygpath > /dev/null; then
    screen=(timeout 90)
    here="$(cygpath -m "$PWD")"
else
    screen=(timeout 240 xvfb-run -a -s "-screen 0 1280x720x24")
fi
for i in $(seq "$times"); do
    out="$here/shots/$name-$i.png"
    log="$here/shots/$name-$i.log"
    start=$(date +%s.%N)
    "${screen[@]}" "$godot" --path game --audio-driver Dummy \
        --disable-vsync "$@" -- --count="$houses" --frames="$frames" --out="$out" ${TOWN_OPTIONS:-} > "$log" 2>&1
    status=$?
    seconds=$(awk -v a="$start" -v b="$(date +%s.%N)" 'BEGIN { printf "%.1f", b - a }')
    [ "$status" -eq 0 ] || failed=$((failed + 1))
    echo "SHOT | $name | run $i | ${seconds} s | exit $status | $(grep -m1 '^SPIKE' "$log")"
    if [ "$status" -ne 0 ] || [ "$i" -eq 1 ]; then grep -v '^SPIKE' "$log" | head -n 25; fi
done
distinct=$(sha256sum shots/"$name"-*.png 2>/dev/null | cut -d' ' -f1 | sort -u | wc -l)
echo "SHOTS | $name | $((times - failed)) of $times worked | $distinct distinct picture(s)"
echo "| screenshot $name | $((times - failed)) of $times, $distinct distinct | - |" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
# Keep one picture per kind.
find shots -name "$name-*.png" ! -name "$name-1.png" -delete
exit 0
