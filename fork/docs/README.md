# The fork's documentation

GaggiMate on a Gaggiuino PCB v3 as a drop-in software swap: the board, its STM32F411 BlackPill, the ESP32-S3 N16R8
headless module on J1 and the cables stay as they are; only the firmware changes ([ADR 11](adr/0011-goal-a-drop-in-software-swap.md)).
On the owner's machine a wide touch display has the module's place ([ADR 47](adr/0047-a-wide-touch-display-replaces-the-module.md)).

## Where things stand

As of 2027-01-02. This is the one place for the machine's state: which build each board runs, which bootloader, and
what has been checked on the machine and when. The other docs link here rather than repeat it; what a bench check
showed is in the [lab notebook](lab-notebook/README.md) by date.

- Both boards run GaggiMate on the owner's Gaggia Classic, on mains, in daily use. Since 2027-01-02 they run the
  test build `v1.10.0-g73f34ba` (BENCH: installed over Wi-Fi and read back,
  [#702](https://github.com/pvyleta/gaggimate/issues/702)).
- [The wide display](hardware/wide-display.md) is on J1 in the module's place since 2026-12-26. Heating, a flush, shots,
  steam, a drink that goes from its shot to steam, and updates over Wi-Fi passed on the machine by 2026-12-31
  ([lab notebook](lab-notebook/2026-12-31.md)).
- The last release is `v1.10.0-mateuino2` (2026-12-13), which the BlackPill and the module ran before. It has no image for
  the wide display. It is the first release with the heater-rise check on (ADR 43). It went on both boards on 2026-12-13
  (UNVERIFIED: from the install's report and the test plan in
  [#380](https://github.com/pvyleta/gaggimate/issues/380#issuecomment-8012432426); [lab notebook, 2026-12-24](lab-notebook/2026-12-24.md)).
- No release has what `master` gained after `mateuino2`, the wide display's firmware included
  ([#375](https://github.com/pvyleta/gaggimate/issues/375)).
- The BlackPill has bootloader v3, flashed over the ST-Link on 2026-12-11
  ([#219](https://github.com/pvyleta/gaggimate/issues/219); the sitting's
  [sheet](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/st-link-sitting-2026-12-11.md) and [results](lab-notebook/2026-12-11.md)).
- The BlackPill updates through the display on J1, and the display updates over Wi-Fi from the fork's releases
  ([firmware-update.md](architecture/firmware-update.md), [releasing.md](runbooks/releasing.md)).
- The work is tracked in [GitHub Issues](https://github.com/pvyleta/gaggimate/issues); every open
  issue has a priority, P3 being the backlog.
  The repository and its docs were restructured in December 2026
  ([#205](https://github.com/pvyleta/gaggimate/issues/205)).

## What is where

| Folder or file | What it holds |
|---|---|
| [architecture/](architecture/overview.md) | How the fork works: the [overview](architecture/overview.md), [the STM32 port](architecture/stm32-port.md), [updating the BlackPill](architecture/firmware-update.md), [faults and watchdogs](architecture/faults-and-watchdog.md), [the remote log](architecture/remote-log.md), [the display's own log](architecture/display-log.md), [the display's screen over Wi-Fi](architecture/remote-screen.md), and [upstream GaggiMate, as far as the fork depends on it](architecture/gaggimate.md) |
| [hardware/](hardware/gaggiuino-v3-board.md) | [The Gaggiuino board and its pin map](hardware/gaggiuino-v3-board.md), [the module](hardware/module.md), [the wide display](hardware/wide-display.md) that replaced it, [the machine after the Gaggiuino install](hardware/modded-classic.md), [operating the Gaggia Classic](hardware/gaggia-classic.md), [sources](hardware/sources.md) |
| [safety/](safety/hazard-log.md) | [The hazard log](safety/hazard-log.md) and [the rules for work on the machine](safety/mains-test-rules.md) |
| [runbooks/](runbooks/releasing.md) | Step by step: [releasing](runbooks/releasing.md), [merging upstream](runbooks/upstream-merge.md), [at the machine](runbooks/at-the-machine.md), [rollback](runbooks/rollback.md), [the machine drill](runbooks/machine-drill.md) |
| [development/](development/environment.md) | [The PC, WSL2, CI and reviewers](development/environment.md), [testing](development/testing.md), [the git workflow](development/git-workflow.md), [troubleshooting](development/troubleshooting.md) |
| [adr/](adr/README.md) | Architecture decision records: what was decided, when and why |
| [lab-notebook/](lab-notebook/README.md) | The fork's own record of findings, measurements and dead ends, by date |
| [glossary.md](glossary.md) | Terms |
| [ISSUES.md](ISSUES.md), [id-map.md](id-map.md) | Where the old IDs went: cards, side quests and questions to issues; ledger entries to these docs |

The docs were split out of the former ledger, HANDOVER, PLAN and STM32-PORT on 2026-12-10
([#207](https://github.com/pvyleta/gaggimate/issues/207)) and rewritten as references that say how things are now
([#209](https://github.com/pvyleta/gaggimate/issues/209)). How it was found out, and what turned out wrong, is in the
[lab notebook](lab-notebook/README.md) and its [dead ends](lab-notebook/dead-ends.md); why it is so, in the
[ADRs](adr/README.md).
