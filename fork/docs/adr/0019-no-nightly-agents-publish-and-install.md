# 19. No nightly; agents publish and install test builds

- **Status:** Accepted; amended by [ADR 23](0023-what-an-agent-may-install-without.md),
  [ADR 40](0040-releases-are-named-mateuino.md) and [ADR 57](0057-agents-install-firmware-without-asking.md), under which
  no install waits for the owner
- **Date:** 2026-12-08
- **Decided by:** Owner (T-60)
- **Was:** D-19 in the ledger

## Context

[ADR 17](0017-the-module-updates-over-wi-fi.md) sent test builds out as the rolling `nightly` pre-release, which reaches
only a module whose update channel is set to nightly, and the owner had to press Update. The `nightly` channel does not
suit the fork's builds. Two untagged builds order by the text of their hashes, not by their age, so the module cannot
tell which is newer, and a module switched back to `latest` took only the next release (L-174, L-177, L-184;
[releasing.md](../runbooks/releasing.md#92-how-the-module-orders-versions)). This replaces the part of ADR 17 that used
the `nightly` pre-release; releases stay.

## Decision

**No nightly. Agents publish test builds and install them themselves.** Releases (`v<upstream X.Y.Z>-gaggifree<N>`, on
the owner's request) stay. A test build is the pre-release `v<upstream X.Y.Z>-g<sha7>`: upstream's number and the
commit. Agents publish one and install it on the module over Wi-Fi without asking, whenever a test needs it or the owner
says so; the owner presses nothing. The module installs a test build by its tag. Upstream's own nightly code stays as it
is; what the fork added for nightlies is removed. Safety paths keep their rule: the owner agrees and sets up the machine
first ([mains-test-rules.md](../safety/mains-test-rules.md), AGENTS.md hard rule 5).

## Consequences

The rolling `nightly` pre-release is gone. On 2026-12-09 [ADR 23](0023-what-an-agent-may-install-without.md) narrowed
"without asking": the install itself waits for the owner's yes whenever the build changes a file of the controller, the
J1 link or the module's process code, read from the diff. How a test build is made and installed is in
[releasing.md](../runbooks/releasing.md).
