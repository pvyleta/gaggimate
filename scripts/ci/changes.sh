#!/usr/bin/env bash
# Which jobs a change needs. Writes code=true|false and web=true|false to $GITHUB_OUTPUT (stdout without it).
#
#   scripts/ci/changes.sh [base-ref]     without a base, or with one that is not here, everything runs
#
# code: anything but Markdown changed. web: something under web/ changed. A change to the fork's CI runs everything.
set -euo pipefail

base=${1:-}
code=true
web=true
if [[ -n "$base" ]] && git rev-parse --verify --quiet "${base}^{commit}" >/dev/null; then
    files=$(git diff --name-only --no-renames "$base" HEAD)
    code=false
    web=false
    if grep -qv '\.md$' <<<"$files"; then code=true; fi
    if grep -q '^web/' <<<"$files"; then web=true; fi
    if grep -qE '^(\.github/workflows/fork-ci\.yml|\.github/actions/fork-|scripts/ci/)' <<<"$files"; then
        code=true
        web=true
    fi
fi
printf 'code=%s\nweb=%s\n' "$code" "$web" | tee -a "${GITHUB_OUTPUT:-/dev/null}"
