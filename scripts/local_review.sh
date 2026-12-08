#!/usr/bin/env bash
# A CodeRabbit review of this branch's commits on this PC, before they are pushed (AGENTS.md, Git workflow).
#
#   bash scripts/local_review.sh [base-ref]     default: origin/master
#   CODERABBIT   the CLI (default: coderabbit on PATH, else where its Windows installer puts it)
#
# It must never cost money. It passes no option that spends usage credits and takes none from the caller, and it starts
# a review only while the account's usage billing is reported as inactive and an included review is left. The billing
# test is the one that protects: the account's setting for reviews over the limit can be "Automatic", which bills them
# without any option, and the count of included reviews is not reserved, so another session can use the last one between
# the check and the review. What stays open: billing switched on in those few seconds.
#
# Exit status: 0 the review ran (read its findings), 2 wrong use, 3 skipped (say so and carry on), anything else is the
# CLI's own failure.
set -euo pipefail

skip() {
    echo "local_review: skipped: $*" >&2
    exit 3
}

if [[ $# -gt 1 || "${1:-}" == -* ]]; then
    echo "usage: bash scripts/local_review.sh [base-ref]" >&2
    exit 2
fi
ref=${1:-origin/master}
cd "$(git rev-parse --show-toplevel)"

cr=${CODERABBIT:-$(command -v coderabbit || true)}
# The installer extends the user's PATH, but programs that were already running do not see that.
if [[ -z "$cr" && -n "${LOCALAPPDATA:-}" ]]; then
    cr="$(cygpath -u "$LOCALAPPDATA")/Programs/coderabbit/coderabbit.exe"
fi
[[ -n "$cr" && -x "$cr" ]] || skip "the CodeRabbit CLI is not installed"
# Absolute, because the second try below runs from another folder.
cr="$(cd "$(dirname "$cr")" && pwd)/$(basename "$cr")"

base=$(git merge-base "$ref" HEAD) || {
    echo "local_review: no common commit with $ref" >&2
    exit 2
}
[[ "$base" != "$(git rev-parse HEAD)" ]] || skip "no commits on top of $ref"

# Anything unexpected here (signed out, a changed output format) fails one of the two checks, and that skips the review.
usage=$("$cr" usage --agent 2>/dev/null || true)
grep -q '"usageBillingStatus":"inactive"' <<<"$usage" ||
    skip "usage billing is not reported as inactive, so a review could be charged, or the usage could not be read"
left=$(grep -o '"includedReviews":{[^}]*}' <<<"$usage" | grep -o '"remaining":[0-9]*' | cut -d: -f2 || true)
[[ "$left" =~ ^[1-9][0-9]*$ ]] || skip "no included review is left this hour, or the usage could not be read"
echo "local_review: $left included reviews left; reviewing $(git rev-list --count "$base"..HEAD) commits since $ref" >&2

head=$(git rev-parse HEAD)
top=$(git rev-parse --show-toplevel)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

status=0
"$cr" review --committed --base-commit "$base" --agent | tee "$tmp/out" || status=$?
if [[ $status -eq 0 ]] || ! grep -q 'Failed to start review' "$tmp/out"; then exit "$status"; fi

# CodeRabbit can refuse to start a review for a checkout it links to a GitHub repository, while it reviews the same
# files in a repository with no remote. So try once more in a throwaway one: the base as master and, on top of it, one
# commit with this branch's files and messages. Only committed files get there.
echo "local_review: CodeRabbit did not start; trying a temporary copy that is not linked to GitHub" >&2
copy=$tmp/copy
git init -q "$copy"
git -C "$copy" config core.autocrlf false
git -C "$copy" fetch -q --no-tags --depth=1 "file://$top" "$base" "$head"
git -C "$copy" checkout -q -b master "$base"
commit=$(git log --format=%B "$base..$head" |
    git -C "$copy" -c user.name=local_review -c user.email=local_review@invalid commit-tree "$head^{tree}" -p "$base")
git -C "$copy" checkout -q -b review "$commit"
status=0
(cd "$copy" && "$cr" review --committed --base master --agent) || status=$?
exit "$status"
