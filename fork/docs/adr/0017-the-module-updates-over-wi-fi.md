# 17. The module updates over Wi-Fi from the fork's releases

- **Status:** Accepted; amended by [ADR 19](0019-no-nightly-agents-publish-and-install.md), [ADR 39](0039-a-new-module-image-is-kept-only-once-healthy.md) and [ADR 40](0040-releases-are-named-mateuino.md)
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-17 in the ledger

## Context

The owner wants updates and checks over Wi-Fi, not with cables. After SQ-02 a new module image brings the BlackPill's
controller along, which left the module's own image as the one cable still needed for routine updates. This replaces
[ADR 14](0014-no-tags-and-no-releases-builds.md), under which the fork had no releases. SQ-05 (#90) compared four ways:

- **A. Push from the PC** with ArduinoOTA (`espota`), behind a password and only while the machine is idle. It installs
  any build, but needs Windows Firewall to allow the connect-back and leaves a listener always on.
- **B. An upload endpoint on the module,** behind a digest password. It is more custom code, and flash writes in the web
  server's task stall the web server and Wi-Fi.
- **C. A release URL served on the LAN** by the PC. It is the most code, needs HTTPS or a flag that allows `http://`, and
  changes the most upstream files.
- **D. Releases on the fork's GitHub,** installed with Update in the web UI or the Android app, the way upstream's module
  updates. It needs no firmware change, because the module's env already follows the fork (L-145), but only tagged
  builds can be installed.

The assistant recommended A. The owner chose D.

## Decision

**The module updates over Wi-Fi the way upstream's does: from releases on the fork (SQ-05 option D).** Releases come
back with the tag scheme `v<upstream X.Y.Z>-gaggifree<N>` ([releasing.md](../runbooks/releasing.md#31-the-tag-scheme)),
published with `fork/scripts/release/release_fork.sh` and installed with Update in the web UI or the Android app. Since
SQ-02 a module release also carries the controller. Builds that need testing go out publicly as the rolling `nightly`
pre-release, which only a module set to the nightly channel sees (L-174). With the simulator, fewer of them need the
machine. Tags and releases are made when the owner asks (AGENTS.md hard rule 5,
[ADR 15](0015-changes-land-through-pull-requests.md)).

As upstream does it: there is no push password, the update needs internet (home Wi-Fi, not the module's own access
point), no idle check and no standby come before it, and a new image is kept at once with no rollback. The idle check
and standby are proposed as T-55, and the rollback as T-56, both written so that they could go to upstream later.

## Consequences

The web UI update becomes the routine path. [mains-test-rules.md](../safety/mains-test-rules.md) rule 4 (then PLAN
section 3 rule 4) allows it once a release has been rehearsed off mains (SQ-05 stage 2).
[ADR 19](0019-no-nightly-agents-publish-and-install.md) replaced the part about the `nightly` pre-release the same day, and
[ADR 39](0039-a-new-module-image-is-kept-only-once-healthy.md) the part about keeping a new image at once (2026-12-11). The
path itself is in [releasing.md](../runbooks/releasing.md) and [firmware-update.md](../architecture/firmware-update.md).
