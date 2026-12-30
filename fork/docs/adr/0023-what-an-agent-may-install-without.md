# 23. What an agent may install without asking

- **Status:** Superseded by [ADR 57](0057-agents-install-firmware-without-asking.md); amended by #208 (since 2026-12-10 the list of paths is `fork/scripts/dev/install_needs_owner.py`)
  and by #240 (since 2026-12-11 the script takes the versions both boards run)
- **Date:** 2026-12-09
- **Decided by:** Owner (T-80, option 3)
- **Was:** D-T80-1 in the ledger

## Context

[ADR 19](0019-no-nightly-agents-publish-and-install.md) lets an agent install a test build without asking, except one
that "changes a safety path". Hard rule 1 names only the boiler temperature cut-offs, the link-loss stop, the fail-safe
and the task watchdog. The code that decides when the outputs switch is not on that list: the heater PID and its timing,
the pump control, the switch handling, the start-up hold and the module's processes. An agent would have to judge each
diff, on the owner's daily machine, on mains.

An install is not inert either. The module restarts, runs the boiler fill (on here, so the pump runs at full power for one
second) and applies the startup mode (Brew here, so the heater comes on), and the BlackPill takes the controller that the
build carries. Four options were put to the owner: (1) keep the judgement, (2) widen hard rule 1's list in words, which
is still a judgement per diff, (3) draw the line by the files the build changes, and (4) option 3 plus a refusal in
`gm.py update`. The owner chose option 3. This narrows ADR 19.

## Decision

**An agent installs a build on its own only when the build leaves what switches the heater, pump and valve as it is. The
line is drawn by the files the build changes, not by judgement.** An install waits for the owner's yes when `git diff
--stat` between the tag the machine runs and the tag to install lists a file under the controller
(`lib/GaggiMateController`, `lib/NayrodPID`, `src/controller`, `fork/stm32/lib`, `fork/stm32/bootloader`,
`fork/scripts/build/stm32_sources.py`, `platformio.ini`, `fork/platformio.ini`), the J1 link (`lib/NanoPbComm`) or the
module's process code (`src/display/core/process`, `Controller`, `ControllerSlots`, `ButtonHandler`,
`StartupModeHold.h`, `SwitchResync.h`, `BoilerFillPlugin.cpp`), or when the running build's commit cannot be fetched. A
build that changes a safety path (hard rule 1, which now also names T-71's zero-cross watchdog) still needs the set-up
of [mains-test-rules.md](../safety/mains-test-rules.md).

## Consequences

AGENTS.md hard rule 5 has the command. Not done: `gm.py update` does not check this itself (option 4), which would be
its own card. Since 2026-12-10 the paths are kept in `fork/scripts/dev/install_needs_owner.py`, which an agent runs
before an install (#208), so the list above is the one decided on 2026-12-09 and the script's is the current one.
Since 2026-12-11 (#240) the script takes the module's and the controller's running versions, which differ after a
rejected trial or an ST-Link flash: the files of both diffs count, and a controller build that is no tag means asking
the owner. A
change to the controller, the link or the process code always costs the owner a yes, including one that was not meant as
a safety change.
