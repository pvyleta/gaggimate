#!/usr/bin/env bash
# Lists the C and C++ files that this fork added since the commit where it last took upstream's code, so that checks can
# look at the fork's own files. Generated and vendor folders are left out (AGENTS.md, hard rule 8).
#
#   fork/scripts/ci/fork_files.sh
#   UPSTREAM_REF  upstream's branch (default upstream/master)
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

upstream=${UPSTREAM_REF:-upstream/master}
merge_base=$(git merge-base HEAD "$upstream") || {
    echo "fork_files: no common commit with $upstream; fetch upstream or set UPSTREAM_REF" >&2
    exit 1
}
git diff --name-only --no-renames --diff-filter=A "$merge_base" HEAD -- \
    '*.c' '*.cpp' '*.h' '*.hpp' ':(exclude)src/display/ui' ':(exclude)src/display/drivers' ':(exclude)fork/ui-wide/eez' ':(exclude)fork/ui-wide/drinks/assets'
