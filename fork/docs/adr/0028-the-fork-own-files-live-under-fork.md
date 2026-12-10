# 28. The fork's own files live under fork/

- **Status:** Accepted; amended by [ADR 35](0035-generic-display-hooks-need-no-build-flag.md)
- **Date:** 2026-12-09
- **Decided by:** Owner

## Context

The fork's code, scripts, simulators, tests and docs were spread over about fifteen places among upstream's files, so
it was hard to see what the fork adds, and upstream merges touched more than they had to.

## Decision

Everything the fork adds that does not have to sit among upstream's files lives under one top-level `fork/` folder:
the STM32 port's libraries and bootloader, the BlackPill simulator, the fork's scripts, its docs and its PlatformIO envs
(read through one `extra_configs` line). Its native test suites are in `test/fork/`, because PlatformIO reads tests from
one folder. What stays among upstream's files: hooks behind `GM_*` and `GAGGIUINO_V3` flags, fixes of upstream bugs
(they may be offered upstream), files that upstream code includes and compiles (their final place is part of the code
cleanup, #211), `src/controller/stm32_image_info.cpp` (PlatformIO builds programs from `src/` only; #231 found that a source filter can
reach under `fork/` and moved it to `fork/stm32/app/`), and `AGENTS.md`,
`CLAUDE.md` and `.github/`, where the tools look for them. The name `fork/` may change later.

## Consequences

Done in #210 with every firmware image byte-identical to before. A new fork-only file goes under `fork/`.
