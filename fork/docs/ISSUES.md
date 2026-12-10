# Issues

Work on the fork is tracked in [GitHub Issues](https://github.com/pvyleta/gaggimate/issues) and on the fork's project board. The
task cards (`T-NN`), side quests (`SQ-NN`), the ledger's questions (`Q-NN`) and the ideas in `SHELVED.md` were moved
there on 2026-12-09, done and shelved ones included, each as an issue that keeps its old ID in its title and links its
pull requests. The files as they last stood are at commit
[`40fc377`](https://github.com/pvyleta/gaggimate/tree/40fc377f7213b1092cad35db7244a0f84b726ee1/docs/fork).

Old IDs still appear in commit messages, code comments and the ledger. This table resolves them; the issue itself says
whether the work is open, done or set aside.

## Side quests

| ID | Issue | Title |
|---|---|---|
| SQ-01 | [#86](https://github.com/pvyleta/gaggimate/issues/86) | Steam refill from an energy budget |
| SQ-02 | [#87](https://github.com/pvyleta/gaggimate/issues/87) | Update the BlackPill through the module |
| SQ-03 | [#88](https://github.com/pvyleta/gaggimate/issues/88) | Controller log and console over Wi-Fi |
| SQ-04 | [#89](https://github.com/pvyleta/gaggimate/issues/89) | Native MCP server on the ESP32 |
| SQ-05 | [#90](https://github.com/pvyleta/gaggimate/issues/90) | Update the module over Wi-Fi |
| SQ-06 | [#91](https://github.com/pvyleta/gaggimate/issues/91) | Code at upstream's bar, through an agentic PR pipeline |
| SQ-07 | [#92](https://github.com/pvyleta/gaggimate/issues/92) | Simulate the machine on the PC |

## Task cards

| ID | Issue | Title |
|---|---|---|
| T-01 | [#93](https://github.com/pvyleta/gaggimate/issues/93) | Build the real web UI into the headless firmware |
| T-02 | [#94](https://github.com/pvyleta/gaggimate/issues/94) | Point web UI updates at the fork; no controller updates |
| T-03 | [#95](https://github.com/pvyleta/gaggimate/issues/95) | Release pipeline on the fork |
| T-04 | [#96](https://github.com/pvyleta/gaggimate/issues/96) | Force outputs off in the STM32 fault paths |
| T-05 | [#97](https://github.com/pvyleta/gaggimate/issues/97) | Watchdog that checks the control tasks |
| T-06 | [#98](https://github.com/pvyleta/gaggimate/issues/98) | Bring-up diagnostics: stacks, heap, ADC timing |
| T-07 | [#99](https://github.com/pvyleta/gaggimate/issues/99) | Small STM32 cleanups |
| T-08 | [#100](https://github.com/pvyleta/gaggimate/issues/100) | Scale-less shots from the pump flow estimate |
| T-09 | [#101](https://github.com/pvyleta/gaggimate/issues/101) | Run the native tests through PlatformIO |
| T-10 | [#102](https://github.com/pvyleta/gaggimate/issues/102) | Read the machine facts |
| T-11 | [#103](https://github.com/pvyleta/gaggimate/issues/103) | Back up both boards |
| T-12 | [#104](https://github.com/pvyleta/gaggimate/issues/104) | Controller bring-up, mains unplugged |
| T-13 | [#105](https://github.com/pvyleta/gaggimate/issues/105) | Display link bring-up, mains unplugged |
| T-14 | [#106](https://github.com/pvyleta/gaggimate/issues/106) | Mains tests, staged |
| T-15 | [#107](https://github.com/pvyleta/gaggimate/issues/107) | Fault post-mortem across the reset; unused interrupt vectors |
| T-16 | [#108](https://github.com/pvyleta/gaggimate/issues/108) | Keep upstream's workflows from running on the fork |
| T-17 | [#109](https://github.com/pvyleta/gaggimate/issues/109) | Make the controller's log never wait for the USB host |
| T-18 | [#110](https://github.com/pvyleta/gaggimate/issues/110) | Pace the serial `S` status dump so the non-blocking log keeps all of it |
| T-19 | [#111](https://github.com/pvyleta/gaggimate/issues/111) | Seed the thermocouple filter; 115200 baud fallback for the display link |
| T-20 | [#112](https://github.com/pvyleta/gaggimate/issues/112) | End a running brew when the controller link drops (was "re-apply targets after a restart") |
| T-21 | [#113](https://github.com/pvyleta/gaggimate/issues/113) | Shot history on the module's SD reader |
| T-22 | [#114](https://github.com/pvyleta/gaggimate/issues/114) | Version stamp for untagged builds |
| T-23 | [#115](https://github.com/pvyleta/gaggimate/issues/115) | Upstream-merge runbook |
| T-24 | [#116](https://github.com/pvyleta/gaggimate/issues/116) | Update the BlackPill through the module |
| T-25 | [#117](https://github.com/pvyleta/gaggimate/issues/117) | Controller log and console over Wi-Fi (SQ-03 stage 1) |
| T-26 | [#118](https://github.com/pvyleta/gaggimate/issues/118) | Autofill autotune heater wattage from machine profiles |
| T-27 | [#119](https://github.com/pvyleta/gaggimate/issues/119) | Keep PID autotune alive under the STM32 task watchdog |
| T-28 | [#120](https://github.com/pvyleta/gaggimate/issues/120) | A machine-profile reload must not undo autotuned PID gains |
| T-29 | [#121](https://github.com/pvyleta/gaggimate/issues/121) | Native read-only MCP server on the ESP32 (SQ-04 stage 1) |
| T-30 | [#122](https://github.com/pvyleta/gaggimate/issues/122) | Bootloader and slot builds (SQ-02 stage 1) |
| T-31 | [#123](https://github.com/pvyleta/gaggimate/issues/123) | Receiver and module side of the update (SQ-02 stage 2) |
| T-32 | [#124](https://github.com/pvyleta/gaggimate/issues/124) | Bench the update through the module (SQ-02 stage 3) |
| T-33 | [#125](https://github.com/pvyleta/gaggimate/issues/125) | Test that guards the frozen link against upstream merges |
| T-34 | [#126](https://github.com/pvyleta/gaggimate/issues/126) | Release script embeds the controller images; nightly pre-releases (SQ-05 stage 1) |
| T-35 | [#127](https://github.com/pvyleta/gaggimate/issues/127) | Controller update before the startup mode; rejection note counts every crash |
| T-36 | [#128](https://github.com/pvyleta/gaggimate/issues/128) | Zero-cross count at a power-on with mains |
| T-37 | [#129](https://github.com/pvyleta/gaggimate/issues/129) | The follow-up's `INFO` must not keep a waiting bootloader in update mode |
| T-38 | [#130](https://github.com/pvyleta/gaggimate/issues/130) | Fork CI and image comparison (SQ-06 stage 0) |
| T-39 | [#131](https://github.com/pvyleta/gaggimate/issues/131) | Reviewers, merge gate and the new git workflow (SQ-06 stage 0) |
| T-40 | [#132](https://github.com/pvyleta/gaggimate/issues/132) | Move the fork's docs to `fork/docs/` (SQ-06 stage 1) |
| T-41 | [#133](https://github.com/pvyleta/gaggimate/issues/133) | Comments that explain why, not history (SQ-06 stage 1) |
| T-42 | [#134](https://github.com/pvyleta/gaggimate/issues/134) | Formatting and static-analysis warnings (SQ-06 stage 1) |
| T-43 | [#135](https://github.com/pvyleta/gaggimate/issues/135) | Split the port into compat, runtime and boot libraries (SQ-06 stage 2) |
| T-44 | [#136](https://github.com/pvyleta/gaggimate/issues/136) | Upstream naming in the fork's code (SQ-06 stage 2) |
| T-45 | [#137](https://github.com/pvyleta/gaggimate/issues/137) | Named constants, one task table, local duplicates (SQ-06 stage 2) |
| T-46 | [#138](https://github.com/pvyleta/gaggimate/issues/138) | Replace the shim's hacks (SQ-06 stage 3) |
| T-47 | [#139](https://github.com/pvyleta/gaggimate/issues/139) | Stubs that tell the truth (SQ-06 stage 3) |
| T-48 | [#140](https://github.com/pvyleta/gaggimate/issues/140) | Fault injection in its own env; diagnostics out of the watchdog path (SQ-06 stage 3) |
| T-49 | [#141](https://github.com/pvyleta/gaggimate/issues/141) | Fewer #ifdefs in upstream's controller and link code (SQ-06 stage 3) |
| T-50 | [#142](https://github.com/pvyleta/gaggimate/issues/142) | The display side as plugins; one OTA sender (SQ-06 stage 3) |
| T-51 | [#143](https://github.com/pvyleta/gaggimate/issues/143) | Bootloader cleanup (SQ-06 stage 3) |
| T-52 | [#144](https://github.com/pvyleta/gaggimate/issues/144) | Build configuration (SQ-06 stage 4) |
| T-53 | [#145](https://github.com/pvyleta/gaggimate/issues/145) | Scripts and tests (SQ-06 stage 4) |
| T-54 | [#146](https://github.com/pvyleta/gaggimate/issues/146) | Strict gates, whole-fork review and the bench (SQ-06 stage 5) |
| T-55 | [#147](https://github.com/pvyleta/gaggimate/issues/147) | Refuse an update while a process runs, and go to standby first (SQ-05 Q4, Q6) |
| T-56 | [#148](https://github.com/pvyleta/gaggimate/issues/148) | Roll back a module image that does not come up healthy (SQ-05 Q5) |
| T-57 | [#149](https://github.com/pvyleta/gaggimate/issues/149) | Why the module restarted three times after the first on-mains start of `v1.10.0-gaggifree1` |
| T-58 | [#150](https://github.com/pvyleta/gaggimate/issues/150) | Triage the serious findings of the first whole-fork review |
| T-59 | [#151](https://github.com/pvyleta/gaggimate/issues/151) | Keep the PC's ccache hook in the repo, with a set-up script |
| T-60 | [#152](https://github.com/pvyleta/gaggimate/issues/152) | Test builds as pre-releases, installed by agents over Wi-Fi; no nightly (D-19) |
| T-61 | [#153](https://github.com/pvyleta/gaggimate/issues/153) | Turn silent memory and arithmetic errors into faults: MPU guards, division trap, own fault vectors |
| T-62 | [#154](https://github.com/pvyleta/gaggimate/issues/154) | Build the display simulator from a copy of the sources inside WSL |
| T-63 | [#155](https://github.com/pvyleta/gaggimate/issues/155) | `sim.sh shot` says it saved a file it did not write |
| T-64 | [#156](https://github.com/pvyleta/gaggimate/issues/156) | BlackPill sim: see every Renode that runs, and Renode's own errors |
| T-65 | [#157](https://github.com/pvyleta/gaggimate/issues/157) | The controller reports its heater at the last PID output after a stop |
| T-66 | [#158](https://github.com/pvyleta/gaggimate/issues/158) | A new worktree's second firmware build on Windows compiles everything again |
| T-67 | [#159](https://github.com/pvyleta/gaggimate/issues/159) | Keep pull requests from rewriting the same lines of HANDOVER.md |
| T-68 | [#160](https://github.com/pvyleta/gaggimate/issues/160) | `gm.py update` must not turn Brew back on after someone chose Standby |
| T-69 | [#161](https://github.com/pvyleta/gaggimate/issues/161) | A latching brew or steam switch left on is no new press when the controller link comes up |
| T-70 | [#162](https://github.com/pvyleta/gaggimate/issues/162) | The bootloader's `INFO` reports a rejection in the boot that wrote it |
| T-71 | [#163](https://github.com/pvyleta/gaggimate/issues/163) | The pump's gate goes low when the zero-cross edges stop |
| T-72 | [#164](https://github.com/pvyleta/gaggimate/issues/164) | Recover a stuck I2C bus, and never regulate on a frozen pressure reading |
| T-73 | [#165](https://github.com/pvyleta/gaggimate/issues/165) | Show why an update was refused, in the web app and in `gm.py` |
| T-74 | [#166](https://github.com/pvyleta/gaggimate/issues/166) | One file per ledger entry and card; new ledger IDs numbered within their card |
| T-75 | [#167](https://github.com/pvyleta/gaggimate/issues/167) | Simulate the whole machine, including a controller update through the module (SQ-07 stage 5) |
| T-76 | [#168](https://github.com/pvyleta/gaggimate/issues/168) | A controller update the BlackPill refuses is tried again when it can succeed, and not at every start |
| T-77 | [#169](https://github.com/pvyleta/gaggimate/issues/169) | Stop a heater that runs hard while the boiler's reading does not rise |
| T-79 | [#170](https://github.com/pvyleta/gaggimate/issues/170) | A switch back refused before a transfer leaves the bootloader waiting, at every start |
| T-80 | [#171](https://github.com/pvyleta/gaggimate/issues/171) | What an agent may install on its own: cover everything that switches heat, pump or valve |
| T-81 | [#172](https://github.com/pvyleta/gaggimate/issues/172) | Release the pressure left in the group at idle; the boiler fill on a hot boiler |
| T-82 | [#173](https://github.com/pvyleta/gaggimate/issues/173) | Steam left on: a cap that does not depend on the standby timeout |
| T-83 | [#174](https://github.com/pvyleta/gaggimate/issues/174) | Evidence for the controller's own stops: the over-temperature cut-off, and the switch tasks the watchdog does not watch |
| T-84 | [#175](https://github.com/pvyleta/gaggimate/issues/175) | Test-fault kinds that stall the heater and pump tasks, and the other fail-safe entries |
| T-85 | [#176](https://github.com/pvyleta/gaggimate/issues/176) | Black-box tests of the display firmware in the simulator, against upstream too, and the simulator in CI |
| T-86 | [#177](https://github.com/pvyleta/gaggimate/issues/177) | SQ-07 stage 4d: the BlackPill's safety paths as Robot tests in the sim |
| T-87 | [#178](https://github.com/pvyleta/gaggimate/issues/178) | The BlackPill sim's Robot tests run in CI |
| T-88 | [#179](https://github.com/pvyleta/gaggimate/issues/179) | The release script's web UI size check must allow the linker's padding |
| T-89 | [#180](https://github.com/pvyleta/gaggimate/issues/180) | Name the zero-cross fault on the module instead of "Unknown error" |
| T-90 | [#181](https://github.com/pvyleta/gaggimate/issues/181) | Write down how the owner's Gaggia Classic is operated, for steps agents ask the owner to do |
| T-91 | [#182](https://github.com/pvyleta/gaggimate/issues/182) | Remove `.coderabbit.yaml` once the owner has uninstalled the CodeRabbit app |
| T-92 | [#183](https://github.com/pvyleta/gaggimate/issues/183) | Batch test of `v1.10.0-gaggifree2` on the machine |
| T-93 | [#184](https://github.com/pvyleta/gaggimate/issues/184) | Tune the heater-rise guard's limits on the Gaggia, and make them per-machine before any upstream offer |
| T-94 | [#185](https://github.com/pvyleta/gaggimate/issues/185) | Finish the batch test of `v1.10.0-gaggifree2`: cold start, the fuse, the pins, the rest |
| T-95 | [#186](https://github.com/pvyleta/gaggimate/issues/186) | Switch the heater-rise check off and shelve it (T-77, T-93) |
| T-96 | [#187](https://github.com/pvyleta/gaggimate/issues/187) | A rocker read off first and on a moment later at a controller start is no press (T-69 did not hold in one bench power-up) |
| T-97 | [#188](https://github.com/pvyleta/gaggimate/issues/188) | Show where the BlackPill sim job gets stuck, and fail it sooner |
| T-98 | [#189](https://github.com/pvyleta/gaggimate/issues/189) | Run the BlackPill sim's Robot tests on two runners, so CI waits for them less |

## Ledger questions

| ID | Issue | Title |
|---|---|---|
| Q-01 | [#190](https://github.com/pvyleta/gaggimate/issues/190) | Which ADC chip is on U4 (read the marking)? |
| Q-02 | [#191](https://github.com/pvyleta/gaggimate/issues/191) | Is a scale fitted on J8? |
| Q-05 | [#192](https://github.com/pvyleta/gaggimate/issues/192) | Is anything wired to J9 SSR2 that must not switch with a grind process (L-126)? |
| Q-06 | [#193](https://github.com/pvyleta/gaggimate/issues/193) | Is the IRM-10-5 an isolated module (datasheet)? |
| Q-09 | [#194](https://github.com/pvyleta/gaggimate/issues/194) | Which GPIOs does the module wire to its SD slot? |
| Q-10 | [#195](https://github.com/pvyleta/gaggimate/issues/195) | What are the BlackPill's chip and crystal? |
| Q-11 | [#196](https://github.com/pvyleta/gaggimate/issues/196) | What range is the machine's pressure transducer (as set in Gaggiuino)? |
| Q-12 | [#197](https://github.com/pvyleta/gaggimate/issues/197) | Are the BlackPill's USB-C port and its BOOT0 and NRST buttons reachable with the board installed? |
| Q-13 | [#198](https://github.com/pvyleta/gaggimate/issues/198) | Which Gaggiuino files are on the machine now (STM32 release, headless loader and UI images), and are copies kept? |
| Q-14 | [#199](https://github.com/pvyleta/gaggimate/issues/199) | Weight-target shots without a scale, from the pump flow estimate? |
| Q-15 | [#200](https://github.com/pvyleta/gaggimate/issues/200) | Which tag should the fork's first release carry? |
| Q-16 | [#201](https://github.com/pvyleta/gaggimate/issues/201) | Is the boiler's thermal fuse still in the heater circuit, and what is its rating? |

## Shelved ideas

| ID | Issue | Title |
|---|---|---|
| - | [#202](https://github.com/pvyleta/gaggimate/issues/202) | ESP32-S3 controller in the BlackPill socket (RedPill or custom adapter) |
| - | [#203](https://github.com/pvyleta/gaggimate/issues/203) | Touch display (square 480x480 panel) |
| - | [#204](https://github.com/pvyleta/gaggimate/issues/204) | Upstreaming: contribute the fork's work to jniebuhr/gaggimate |
