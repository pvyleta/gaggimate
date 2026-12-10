# 38. The PC runs only what covers the change; no local review

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Owner

## Context

A larger change was reviewed on the PC before the push, and the simulators' full suites ran there too. GitHub then did
both again on the pull request. The local review uses the same model, rules and subscription as the one on GitHub, which
runs whatever the PC did: with nothing found it doubled the cost, and with something found it cost two reviews, the same
as fixing after GitHub's first one. It could take 15 minutes before the push. Fork CI runs every host suite, the display
simulator's tests and the BlackPill sim's in about 9 minutes (runs of 2026-12-10).

## Decision

**No local review as a step before the push.** `fork/scripts/dev/local_review.sh` stays for when the owner asks.

**On the PC, run only what covers the change:** the host suite, sim test or Robot file for it, and the builds of the envs
it touches. CI does the full run of what it covers. Two things stay on the PC because it does not: the slow BlackPill sim
tests, for a change to heater or temperature control, and the `display` and `display-headless-8m` builds, for a change to
upstream's display code, since no pull request check fails if those break.

## Consequences

A pull request reaches GitHub sooner and a clean one costs one review. A break outside what ran on the PC shows up in CI
instead, and the push that fixes it starts another review. Review findings now all appear as threads on the public pull
request. The nightly full sim run is unchanged.
