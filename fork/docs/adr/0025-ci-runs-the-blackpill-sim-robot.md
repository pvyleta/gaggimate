# 25. CI runs the BlackPill sim's Robot tests

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Assistant (T-87), by the rules in AGENTS.md
- **Was:** D-T87-1 in the ledger

## Context

The BlackPill simulator's Robot suites check what AGENTS.md hard rule 1 protects (the link-loss stop, the fail-safe
after a fault trap) and the update path that the frozen J1 format serves. A controller change must not merge past them.
Running them on display-only or web-only changes would cost 11 to 14 minutes of runner time for nothing, and a nightly
run alone would find a break only after it had merged.

## Decision

**CI runs the BlackPill sim's Robot tests on every pull request and push to `master` that changes what the sim's images
or the sim itself are made from, and a failure fails `ci-gate`.** The paths are `platformio.ini`, `src/controller/`,
`fork/stm32/bootloader/`, all of `lib/` (the controller's library search, `chain+`, may pull in any library there),
`fork/stm32/lib/`, `scripts/auto_firmware_version.py`, `fork/scripts/build/stm32_*.py`,
`fork/scripts/build/gm_slot_header.py` (it writes the header of the `slot.bin` the sim boots), `fork/sim-stm32/` and
`fork/scripts/sim.sh`, Markdown aside, plus the fork's CI files as for every job (`fork/scripts/ci/changes.sh`, output
`stm32sim`). The job runs every Robot file, one per CPU at once (`--jobs $(nproc)`).

## Consequences

A controller change cannot merge past the safety suites. A display-only or web-only change does not pay for the run. The
list of paths is `STM32SIM_PATHS` in `fork/scripts/ci/changes.sh`, and how the job runs today is in
[environment.md](../development/environment.md#42-the-forks-ci).
