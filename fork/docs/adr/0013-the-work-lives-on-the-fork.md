# 13. The work lives on the fork's master

- **Status:** Accepted
- **Date:** 2026-12-07
- **Decided by:** Owner (decided), Assistant (did)
- **Was:** D-13 in the ledger (state: Done)

## Decision

The work lives on the fork's `master`. `master` was only a copy of upstream (`459b16f`), and Claude session worktrees start from `master`, so they lacked the port. `master` was fast-forwarded to `stm32-blackpill-spike` (`3052c87`, no history rewritten), the main checkout switched to it, and it was pushed. From now on: take upstream changes with `git fetch upstream` and `git merge upstream/master` (a merge commit, never a rebase of the pushed `master`), and run the checks D-12 asks for after each such merge; on GitHub's Sync fork never choose Discard commits; a fix meant for upstream starts from `upstream/master`.
