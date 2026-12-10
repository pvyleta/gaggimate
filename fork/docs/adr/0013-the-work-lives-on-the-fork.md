# 13. The work lives on the fork's master

- **Status:** Accepted; amended by [ADR 15](0015-changes-land-through-pull-requests.md)
- **Date:** 2026-12-07
- **Decided by:** Owner (decided), Assistant (did)
- **Was:** D-13 in the ledger

## Context

The fork's `master` was only a copy of upstream (`459b16f`). The port lived on the branch `stm32-blackpill-spike`.
Claude session worktrees start from `master`, so they lacked the port.

## Decision

The work lives on the fork's `master`. `master` was fast-forwarded to `stm32-blackpill-spike` (`3052c87`, no history
rewritten), the main checkout switched to it, and it was pushed. From now on:

- Take upstream's changes with `git fetch upstream` and `git merge upstream/master`: a merge commit, never a rebase of the
  pushed `master`. After each such merge, run the checks that [ADR 12](0012-weight-targets-without-a-scale-upstream.md)
  asks for.
- On GitHub's Sync fork, never choose Discard commits.
- A fix meant for upstream starts from `upstream/master`.

## Consequences

Worktrees start with the port. Landing a change by a local fast-forward was in force only until
[ADR 15](0015-changes-land-through-pull-requests.md), which put every change through a pull request.
