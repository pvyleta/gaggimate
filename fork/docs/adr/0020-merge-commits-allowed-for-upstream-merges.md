# 20. Merge commits allowed for upstream merges

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-20 in the ledger (state: Decided)

## Decision

**Merge commits stay allowed on the fork (amends the squash-only gate of D-15).** The repository setting and the `master merge gate` ruleset allow squash merges and merge commits; rebase merges stay off, and every required check, the review and the resolved conversations are unchanged. An upstream merge lands with `--merge` through a pull request, everything else with `--squash` by convention. GitHub's "Sync fork" button is not used. The owner chose this over switching the setting on and off for each upstream merge, accepting that only convention keeps ordinary pull requests squashed. UPSTREAM.md section 5.
