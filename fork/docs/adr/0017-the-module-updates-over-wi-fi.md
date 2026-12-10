# 17. The module updates over Wi-Fi from the fork's releases

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-17 in the ledger (state: Decided; its nightly test builds replaced by D-19 (2026-12-08))

## Decision

**The module updates over Wi-Fi the way upstream's does: from releases on the fork (SQ-05 option D). Replaces D-14.** Releases come back with the tag scheme `v<upstream X.Y.Z>-gaggifree<N>` (RELEASES.md section 2), published with `fork/scripts/release/release_fork.sh` and installed with Update in the web UI or the Android app. Since SQ-02 a module release also carries the controller. Builds that need testing go out publicly as the rolling `nightly` pre-release, which only a module set to the nightly channel sees (L-174). With the simulator, fewer of them need the machine. Tags and releases are made when the owner asks (hard rule 5, D-15). As upstream: no push password, the update needs internet (home Wi-Fi, not the module's own access point), no idle check or standby before it, and a new image is kept at once with no rollback. The idle check and standby are proposed as T-55 and the rollback as T-56, both written so they could go to upstream later. PLAN section 3 rule 4 allows the web UI update once a release has been rehearsed off mains (SQ-05 stage 2).
