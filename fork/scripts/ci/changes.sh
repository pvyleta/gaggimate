#!/usr/bin/env bash
# Which jobs a change needs. Writes code=, web= and stm32sim=true|false to $GITHUB_OUTPUT (stdout without it).
#
#   fork/scripts/ci/changes.sh [base-ref]     without a base, or with one that is not here, everything runs
#
# code: anything but Markdown changed. web: something under web/ or fork/web-tests/ changed. stm32sim: something that
# the BlackPill sim's two images or the sim itself are made from changed, Markdown aside (T-87). A change to the fork's
# CI runs everything.
set -euo pipefail

# The two images (env:stm32-bootloader, env:controller-stm32-blackpill-a) by platformio.ini and its extra scripts, all of
# lib/ because the controller's library search (chain+) may pull in any of it, gm_slot_header.py because
# stm32_slot_image.py writes slot.bin's header with it, fork/lib/ for the J1 formats both images compile, then the sim and its
# scripts.
STM32SIM_PATHS='^(platformio\.ini|fork/platformio\.ini|src/controller/|lib/|fork/lib/|fork/stm32/|scripts/auto_firmware_version\.py|fork/scripts/build/(stm32_[^/]*|gm_slot_header)\.py|fork/sim-stm32/|fork/scripts/sim\.sh)'

base=${1:-}
code=true
web=true
stm32sim=true
if [[ -n "$base" ]] && git rev-parse --verify --quiet "${base}^{commit}" >/dev/null; then
    files=$(git diff --name-only --no-renames "$base" HEAD)
    code=false
    web=false
    stm32sim=false
    if grep -qv '\.md$' <<<"$files"; then code=true; fi
    if grep -qE '^(web|fork/web-tests)/' <<<"$files"; then web=true; fi
    not_md=$(grep -v '\.md$' <<<"$files" || true)
    if grep -qE "$STM32SIM_PATHS" <<<"$not_md"; then stm32sim=true; fi
    if grep -qE '^(\.github/workflows/fork-|\.github/actions/fork-|fork/scripts/ci/)' <<<"$files"; then
        code=true
        web=true
        stm32sim=true
    fi
fi
printf 'code=%s\nweb=%s\nstm32sim=%s\n' "$code" "$web" "$stm32sim" | tee -a "${GITHUB_OUTPUT:-/dev/null}"
