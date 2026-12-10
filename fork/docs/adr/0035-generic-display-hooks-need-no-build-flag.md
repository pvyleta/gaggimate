# 35. Generic hooks in upstream's display files need no build flag

- **Status:** Accepted; amends [ADR 28](0028-the-fork-own-files-live-under-fork.md)
- **Date:** 2026-12-10
- **Decided by:** Proposed by the agent doing #232; the owner accepts it by merging that pull request

## Context

ADR 28 and AGENTS.md hard rule 3 keep the fork's changes to upstream's files behind `GM_*` and `GAGGIUINO_V3` flags.
#232 turns the module's controller log and controller update into display plugins, so that upstream's files lose their
`#if` blocks for them ([ADR 16](0016-the-fork-code-at-upstream-bar.md) wants fewer). The plugins need a few places to
hook in, and the update sends through upstream's `UartOtaSender`. Putting each of these behind a flag would bring the
`#if` blocks back.

## Decision

A change to upstream's **display** code may go without a build flag when it is generic (it names no fork feature) and
the stock display firmware behaves as before. These are such changes:

- `Controller::setAutomaticMode()` and the events `controller:mode:automatic`, `controller:link:setup` and
  `webui:server:setup`, which do nothing without a listener;
- `UartOtaSender`'s `request()`, `transfer()` and `abort()`, with `run()` built on `transfer()`; `begin()` returns whether
  it could; its answer queue keeps up to 200 B of each answer instead of 6.

Everything else stays as ADR 28 and hard rule 3 say. The controller's code is not covered: the stock `controller` binary
must stay identical.

## Consequences

The stock display images (`display`, `display-headless`, `display-headless-8m`) are no longer built from the same code
paths as before #232; CI builds them, and the display simulator's tests run upstream's behaviour on them. An upstream
merge that changes `UartOtaSender` has these additions to carry over.
