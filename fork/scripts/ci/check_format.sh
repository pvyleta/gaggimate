#!/usr/bin/env bash
# clang-format check (AGENTS.md, hard rule 8): the lines a change touched, and the whole of every file the fork added.
#
#   fork/scripts/ci/check_format.sh [base-ref]     without a base only the fork's files are checked
#   CLANG_FORMAT  the binary (default clang-format); it has to be the pinned version
#   REPORT_ONLY   1: report what is wrong, but exit 0
#   UPSTREAM_REF  see fork/scripts/ci/fork_files.sh
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

VERSION=20.1.8
base=${1:-}
clang_format=$(command -v "${CLANG_FORMAT:-clang-format}") || {
    echo "check_format: clang-format not found; install clang-format==$VERSION" >&2
    exit 2
}
"$clang_format" --version | grep -qF "version $VERSION" || {
    echo "check_format: need clang-format $VERSION, found: $("$clang_format" --version)" >&2
    exit 2
}

report() {
    echo "$1"
    if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
        echo "$1" >>"$GITHUB_STEP_SUMMARY"
    fi
}

findings=0
report "## clang-format $VERSION"

if [[ -n "$base" ]]; then
    # Checked here: a failing git diff below would otherwise pass as "nothing changed".
    git rev-parse --verify --quiet "${base}^{commit}" >/dev/null || {
        echo "check_format: unknown base ref: $base" >&2
        exit 2
    }
    # An upstream merge (fork/docs/runbooks/upstream-merge.md) brings upstream's own lines, which are never reformatted. When HEAD holds newer upstream
    # commits than the base does, the fork's lines are those that differ from that upstream state, so that is the base.
    upstream=${UPSTREAM_REF:-upstream/master}
    if git rev-parse --verify --quiet "${upstream}^{commit}" >/dev/null; then
        upstream_in_head=$(git merge-base HEAD "$upstream" || true)
        upstream_in_base=$(git merge-base "$base" "$upstream" || true)
        if [[ -n "$upstream_in_head" && "$upstream_in_head" != "$upstream_in_base" ]]; then
            report "Upstream merge: the changed lines are taken against upstream's ${upstream_in_head:0:9}, not against the base."
            base=$upstream_in_head
        fi
    fi
    changed=()
    while IFS= read -r file; do
        changed+=("$file")
    # Generated code is left as its generator wrote it, as in fork_files.sh: the wide UI's EEZ output and the drinks'
    # fonts and icons.
    done < <(git diff --name-only --diff-filter=ACMR "$base" HEAD -- \
        '*.c' '*.cpp' '*.h' '*.hpp' ':(exclude)src/display/ui' ':(exclude)src/display/drivers' \
        ':(exclude)fork/ui-wide/eez' ':(exclude)fork/ui-wide/drinks/assets')
    diff=""
    if [[ ${#changed[@]} -gt 0 ]]; then
        # git clang-format exits 1 when it has something to change, and so does a Python error in it, with no diff;
        # anything above 1 is its own failure. A failure must not pass as "formatted".
        rc=0
        diff=$(git clang-format --binary "$clang_format" --diff "$base" HEAD -- "${changed[@]}") || rc=$?
        if ((rc > 1)) || { ((rc == 1)) && ! grep -q '^diff --git' <<<"$diff"; }; then
            echo "check_format: git clang-format failed (exit $rc)" >&2
            exit 2
        fi
    fi
    if grep -q '^diff --git' <<<"$diff"; then
        findings=1
        report "Changed lines that clang-format would rewrite:"
        report '```diff'
        report "$(head -n 400 <<<"$diff")"
        report '```'
    else
        report "Changed lines: formatted (${#changed[@]} C/C++ files changed)."
    fi
fi

added=$(fork/scripts/ci/fork_files.sh)
total=0
unformatted=()
while IFS= read -r file; do
    [[ -n "$file" ]] || continue
    total=$((total + 1))
    "$clang_format" --dry-run --Werror "$file" >/dev/null 2>&1 || unformatted+=("$file")
done <<<"$added"
if [[ ${#unformatted[@]} -gt 0 ]]; then
    findings=1
    report "Files the fork added that are not formatted (${#unformatted[@]} of $total):"
    for file in "${unformatted[@]}"; do
        report "- \`$file\`"
    done
else
    report "Files the fork added: all $total formatted."
fi

if [[ $findings -ne 0 ]]; then
    if [[ "${REPORT_ONLY:-0}" == 1 ]]; then
        echo "::warning title=clang-format::There are formatting findings (report only); see the job summary."
        exit 0
    fi
    exit 1
fi
