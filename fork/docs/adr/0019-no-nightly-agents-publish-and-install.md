# 19. No nightly; agents publish and install test builds

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner (T-60)
- **Was:** D-19 in the ledger (state: Decided)

## Decision

**No nightly; agents publish test builds and install them themselves.** Replaces the part of D-17 that sent test builds out as the `nightly` pre-release; releases (`v<upstream>-gaggifree<N>`, on the owner's request) stay. A test build is the pre-release `v<upstream X.Y.Z>-g<sha7>`, upstream's number and the commit. Agents publish one and install it on the module over Wi-Fi without asking, whenever a test needs it or the owner says so; the owner presses nothing. Upstream's own nightly code stays as it is; what the fork added for nightlies is removed. Safety paths keep their rule: the owner agrees and sets up PLAN section 3 first (AGENTS.md hard rule 5). Since D-T80-1 (2026-12-09) the install itself waits for the owner's yes whenever the build changes a file of the controller, the J1 link or the module's process code, read from the diff.
