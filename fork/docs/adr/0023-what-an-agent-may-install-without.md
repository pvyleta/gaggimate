# 23. What an agent may install without asking

- **Status:** Accepted; since 2026-12-10 the list of paths is `fork/scripts/dev/install_needs_owner.py` (#208)
- **Date:** 2026-12-09
- **Decided by:** Owner (T-80, option 3)
- **Was:** D-T80-1 in the ledger (state: Decided)

## Decision

**An agent installs a build on its own only when the build leaves what switches the heater, pump and valve as it is; the
line is drawn by the files the build changes, not by judgement.** Narrows D-19. Before, an agent asked only when it judged
that a build changed a safety path, and hard rule 1's list left out the code that decides when the outputs switch: the
heater PID and its timing, the pump control, the switch handling, the start-up hold and the module's processes. An install
is not inert either: the module restarts, runs the boiler fill (on here, so the pump runs at full power for 1 s) and applies
the startup mode (Brew here, so the heater comes on), and the BlackPill takes the controller the build carries. So an
install waits for the owner's yes when `git diff --stat` between the tag the machine runs and the tag to install lists a file
under the controller (`lib/GaggiMateController`, `lib/NayrodPID`, `src/controller`, `fork/stm32/lib`, `fork/stm32/bootloader`,
`fork/scripts/build/stm32_sources.py`, `platformio.ini`, `fork/platformio.ini`), the J1 link (`lib/NanoPbComm`) or the module's process code
(`src/display/core/process`, `Controller`, `ControllerSlots`, `ButtonHandler`, `StartupModeHold.h`, `SwitchResync.h`,
`BoilerFillPlugin.cpp`), or when the running build's commit cannot be fetched. AGENTS.md hard rule 5 has the command. A
build that changes a safety path (hard rule 1, which now also names T-71's zero-cross watchdog) still needs PLAN section 3's
set-up. Not done: `gm.py update` does not check this itself (option 4); that would be its own card.
