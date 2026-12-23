#!/usr/bin/env bash
# Builds each env and reports its flash, RAM and image size, on stdout and in the job summary.
#
#   fork/scripts/ci/build_report.sh <env>...
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
export PYTHONUTF8=1
PYTHON="${PYTHON:-python}"
command -v "$PYTHON" >/dev/null 2>&1 || PYTHON=python3
[[ $# -gt 0 ]] || {
    echo "usage: fork/scripts/ci/build_report.sh <env>..." >&2
    exit 2
}

# "RAM:   [=         ]   8.8% (used 28852 bytes from 131072 bytes)" -> 28852
used() {
    sed -n "s/^$1: .*(used \([0-9]*\) bytes from .*/\1/p" "$2" | tail -n 1
}

# A daily image must never hold the faults on purpose; a faulttest image must (fork/stm32/test_fault/gm_test_fault.h).
NM="${NM:-$HOME/.platformio/packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-nm}"
check_test_fault() {
    local env=$1 symbols found=0
    [[ $env == controller-stm32-* || $env == stm32-* ]] || return 0
    symbols=$("$NM" ".pio/build/$env/firmware.elf") # read whole, so that neither a pipe nor a missing file can hide it
    [[ $symbols == *gm_test_fault_poll* ]] && found=1
    if [[ $env == *-faulttest* ]]; then
        ((found)) || { echo "error: $env has no gm_test_fault_poll" >&2 && exit 1; }
    else
        ((!found)) || { echo "error: $env, a daily image, has gm_test_fault_poll" >&2 && exit 1; }
    fi
}

# Only the bench demo may hold the simulator's made-up controller: on the machine it would show invented readings.
check_mock_controller() {
    local env=$1 found
    [[ $env == display-* && $env != *-demo && $env != display-sim* ]] || return 0
    found=$(grep -a -c MockController ".pio/build/$env/firmware.elf" || true)
    [[ $found == 0 ]] || { echo "error: $env has the simulator's MockController" >&2 && exit 1; }
}

log=$(mktemp)
table=$'| env | flash used (B) | RAM used (B) | firmware.bin (B) |\n|---|---|---|---|'
regions=""
for env in "$@"; do
    "$PYTHON" -m platformio run -e "$env" 2>&1 | tee "$log"
    # Read the size and the symbols now: the next env's build may wipe .pio/build.
    check_test_fault "$env"
    check_mock_controller "$env"
    bytes=$(wc -c <".pio/build/$env/firmware.bin" | tr -d ' ')
    flash=$(used Flash "$log")
    ram=$(used RAM "$log")
    # PlatformIO's figures are meaningless for a build without a framework (the bootloader). The linker's own report of
    # its memory regions, "FLASH:  8100 B  16368 B  49.49%", is right.
    memory=$(grep -A 3 '^Memory region' "$log" || true)
    if [[ -n "$memory" ]]; then
        flash=$(awk '$1 == "FLASH:" { print $2 ($3 == "B" ? "" : " " $3) }' <<<"$memory")
        ram=$(awk '$1 == "RAM:" { print $2 ($3 == "B" ? "" : " " $3) }' <<<"$memory")
        regions+=$'\n'"$env, from the linker:"$'\n```\n'"$memory"$'\n```\n'
    fi
    table+=$'\n'"| $env | $flash | $ram | $bytes |"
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
