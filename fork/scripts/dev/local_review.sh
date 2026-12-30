#!/usr/bin/env bash
# A Claude review of this branch's commits on this PC, before they are pushed. It is optional (ADR 38): the review on
# GitHub runs on every pull request anyway. It follows the same rules as that review
# (.github/claude-review/rules.md, D-21) and prints its findings.
#
#   bash fork/scripts/dev/local_review.sh [base-ref]     default: origin/master
#   CLAUDE   the claude CLI (default: claude on PATH, else ~/.local/bin/claude)
#
# It runs on the owner's Claude subscription and never on an API key: fork/scripts/ci/claude_review.py removes
# ANTHROPIC_API_KEY and ANTHROPIC_AUTH_TOKEN from the CLI's environment. Only committed changes are reviewed.
#
# Exit status: 0 the review ran (read its findings), 2 wrong use, 3 skipped (say so and carry on), anything else is the
# CLI's own failure.
set -euo pipefail

if [[ $# -gt 1 || "${1:-}" == -* ]]; then
    echo "usage: bash fork/scripts/dev/local_review.sh [base-ref]" >&2
    exit 2
fi
cd "$(git rev-parse --show-toplevel)"

# The Windows Store's python3 alias opens the Store instead of running, so prefer python where it exists.
py=$(command -v python || command -v python3) || {
    echo "local_review: skipped: no python" >&2
    exit 3
}
PYTHONUTF8=1 exec "$py" fork/scripts/ci/claude_review.py local "$@"
