# 14. No tags and no releases; builds named by their commit

- **Status:** Superseded by [ADR 17](0017-the-module-updates-over-wi-fi.md)
- **Date:** 2026-12-07
- **Decided by:** Owner
- **Was:** D-14 in the ledger (state: Superseded by D-17 (2026-12-08))

## Decision

**No tags and no releases on the fork; builds are named by their commit.** The fork's two envs stamp an untagged build `v0.0.0-g<sha>[-dirty]` (L-166, T-22), and both boards are flashed over the ST-Link and USB. Replaces the tag scheme `v<upstream X.Y.Z>-gaggifree<N>` (RELEASES.md section 2, kept for reference) and closes Q-15. The local tag `v1.10.0-gaggifree1` (on `4db45c7`, never pushed) was deleted. Consequences: the module's web UI update has nothing to find (L-145) and stays unused; T-23's merge runbook tags nothing.
