#!/usr/bin/env bash
# measure.sh <label> <command...>: runs the command and writes how long it took to the log and the job summary.
set -uo pipefail
label="$1"; shift
start=$(date +%s.%N)
"$@"
status=$?
seconds=$(awk -v a="$start" -v b="$(date +%s.%N)" 'BEGIN { printf "%.1f", b - a }')
echo "MEASURE | $label | ${seconds} s | exit $status" >&2
echo "| $label | ${seconds} s | $status |" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
exit $status
