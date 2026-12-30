#!/usr/bin/env bash
# cppcheck, through `pio check` on the STM32 env, over the controller-side files the fork added. Upstream's own check
# (.github/workflows/check.yml) covers src/controller and src/display on the ESP32 envs.
#
#   fork/scripts/ci/cppcheck_fork.sh
#   REPORT_ONLY   1: report the defects, but exit 0
#   UPSTREAM_REF  see fork/scripts/ci/fork_files.sh
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
export PYTHONUTF8=1
PYTHON="${PYTHON:-python}"
command -v "$PYTHON" >/dev/null 2>&1 || PYTHON=python3

added=$(fork/scripts/ci/fork_files.sh)
args=(check -e controller-stm32-blackpill -f '-<*>')
count=0
while IFS= read -r file; do
    case "$file" in
    "" | test/* | sim/* | src/display/* | fork/display/* | fork/lib/gm_update/*) continue ;; # host tests and display code
    esac
    args+=(-f "+<$file>")
    count=$((count + 1))
done <<<"$added"
[[ $count -gt 0 ]] || {
    echo "cppcheck_fork: the fork added no controller-side files" >&2
    exit 2
}
if [[ "${REPORT_ONLY:-0}" != 1 ]]; then
    args+=(--fail-on-defect=medium --fail-on-defect=high)
fi

log=$(mktemp)
status=0
"$PYTHON" -m platformio "${args[@]}" 2>&1 | tee "$log" || status=$?
if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    {
        echo "## cppcheck over $count files the fork added"
        echo '```'
        grep -E '\[(low|medium|high):|^(Total|Component|HIGH|MEDIUM|LOW)|PASSED|FAILED' "$log" | head -n 300 || true
        echo '```'
    } >>"$GITHUB_STEP_SUMMARY"
fi
rm -f "$log"
exit "$status"
