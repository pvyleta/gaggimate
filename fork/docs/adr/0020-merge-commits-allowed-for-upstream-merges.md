# 20. Merge commits allowed for upstream merges

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-20 in the ledger

## Context

[ADR 15](0015-changes-land-through-pull-requests.md) set the gate to squash merges. An upstream merge must land as a
merge commit ([ADR 13](0013-the-work-lives-on-the-fork.md)): a squash would drop upstream's history from `master`, and
the next merge would conflict with itself. Two ways were open: switch the repository's merge setting on and off for each
upstream merge, or allow merge commits for good. The owner chose the second, accepting that only convention then keeps
ordinary pull requests squashed. This amends ADR 15.

## Decision

**Merge commits stay allowed on the fork.** The repository setting and the `master merge gate` ruleset allow squash
merges and merge commits; rebase merges stay off. Every required check, the review and the resolved conversations are
unchanged. An upstream merge lands with `--merge` through a pull request, and everything else with `--squash` by
convention. GitHub's "Sync fork" button is not used.

## Consequences

Nothing enforces which pull request uses which merge type. The procedure is in
[upstream-merge.md](../runbooks/upstream-merge.md#6-the-pull-request-a-merge-commit).
