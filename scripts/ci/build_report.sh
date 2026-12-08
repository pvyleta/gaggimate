#!/usr/bin/env bash
# Builds each env and reports its flash, RAM and image size, on stdout and in the job summary.
#
#   scripts/ci/build_report.sh <env>...
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
export PYTHONUTF8=1
PYTHON="${PYTHON:-python}"
command -v "$PYTHON" >/dev/null 2>&1 || PYTHON=python3
[[ $# -gt 0 ]] || {
    echo "usage: scripts/ci/build_report.sh <env>..." >&2
    exit 2
}

# "RAM:   [=         ]   8.8% (used 28852 bytes from 131072 bytes)" -> 28852
used() {
    sed -n "s/^$1: .*(used \([0-9]*\) bytes from .*/\1/p" "$2" | tail -n 1
}

log=$(mktemp)
table=$'| env | flash used (B) | RAM used (B) | firmware.bin (B) |\n|---|---|---|---|'
regions=""
for env in "$@"; do
    "$PYTHON" -m platformio run -e "$env" 2>&1 | tee "$log"
    # Read the size now: the next env's build may wipe .pio/build.
    bytes=$(wc -c <".pio/build/$env/firmware.bin" | tr -d ' ')
    table+=$'\n'"| $env | $(used Flash "$log") | $(used RAM "$log") | $bytes |"
    # A build without a framework (the bootloader) has no PlatformIO figures; the linker prints its memory regions.
    memory=$(grep -A 4 '^Memory region' "$log" || true)
    if [[ -n "$memory" ]]; then
        regions+=$'\n'"$env, from the linker:"$'\n```\n'"$memory"$'\n```\n'
    fi
done
rm -f "$log"

echo
echo "$table"
echo "$regions"
if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    {
        echo "## Sizes"
        echo "$table"
        echo "$regions"
    } >>"$GITHUB_STEP_SUMMARY"
fi
