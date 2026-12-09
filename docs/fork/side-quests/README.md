# Side quests

Optional projects that fall outside the current goal, which is a drop-in software swap on the
owner's unchanged Gaggiuino hardware (see [PLAN.md](../PLAN.md)). They are improvements to try
once the machine runs well. They are not required for it to run.

How they differ from the other lists:

- [TASKS.md](../TASKS.md) is the work queue for the drop-in swap: one card per session.
- [SHELVED.md](../SHELVED.md) holds ideas that were tried and set aside, each with a branch.
- A side quest is an idea worth doing later. It records what is known, the plan in stages, and
  what each stage needs.

## Index

| ID | Title | Status | Next stage | Owner at the machine |
|---|---|---|---|---|
| [SQ-01](SQ-01-steam-refill-estimate.md) | Steam refill from an energy budget | parked | Stage 0 tools are on branch `sq-01-steam-refill`; the recording is not made. See [SQ-01/HANDOVER.md](SQ-01/HANDOVER.md) | yes |
| [SQ-02](SQ-02-blackpill-update-through-module.md) | Update the BlackPill through the module | done | Stage 3 benched 2026-12-08 (T-32, L-171): the module updates the BlackPill at start | stages 1 and 3 |
| [SQ-03](SQ-03-controller-log-over-wifi.md) | Controller log and console over Wi-Fi | in progress | Stage 2: bench (flash both boards, read the log over Wi-Fi) | stage 2 |
| [SQ-04](SQ-04-native-mcp-server.md) | Native MCP server on the module | parked | Stage 1 is written on branch `sq-04-native-mcp` and never flashed; stage 2 is the curl check and a client on the module. See [SQ-04/HANDOVER.md](SQ-04/HANDOVER.md) | stage 2 only |
| [SQ-05](SQ-05-module-update-over-wifi.md) | Update the module over Wi-Fi | in progress | Stage 3: the module's first update on mains (needs the next release) and the docs. Both boards run `v1.10.0-gaggifree1` since 2026-12-08 (L-179, L-180); module restarts after that power-on: T-57 | stages 2 and 3 |
| [SQ-06](SQ-06-upstream-grade-code.md) | Code at upstream's bar, through an agentic PR pipeline | in progress | Stages 0 and 1 so far: T-38, T-39, T-40 done. Next: T-41 (comments) | stage 5 (T-54) |
| [SQ-07](SQ-07-simulate-the-machine.md) | Simulate the machine on the PC | parked | Stages 1 to 4 done (4d, the safety tests, 2026-12-09, L-T86-1); stage 5 shelved by the owner (T-75) | no |

**Status** is one of: `idea` (written up, nothing run), `in progress` (a stage is under way),
`parked` (waiting on something, which the file says), `done`, or `dropped` (the file says why).

## Layout

- One file per quest: `SQ-NN-short-name.md`, written from [TEMPLATE.md](TEMPLATE.md).
- Anything else a quest produces, such as scripts or recordings, goes in a folder named after
  its ID: `SQ-NN/`.
- Use the next free number. Never reuse a number, even for a dropped quest.

## Rules

1. The standing rules in [PLAN.md](../PLAN.md) section 3 apply to side quests too. Keep firmware
   changes behind a build flag or in `ports/stm32`, make no web UI changes, and never weaken
   the boiler temperature cut-offs (AGENTS.md hard rule 1) or the link-loss stop.
2. Facts in a quest file carry the [LEDGER.md](../LEDGER.md) status labels: VERIFIED,
   DERIVED, UNVERIFIED, BENCH. Once a fact is settled, copy it into the ledger (a `docs/fork/ledger/` entry numbered within the card) and point to it.
3. To start a quest, the owner says **"Do SQ-NN stage N"**. The agent does that stage only,
   adds a dated line to the quest's log, and updates the index above.
4. If a stage changes firmware, it gets a card in [docs/fork/tasks/](../tasks/README.md) first, so the build
   and size checks in the TASKS protocol run on it.
