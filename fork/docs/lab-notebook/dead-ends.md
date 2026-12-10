# Lab notebook: dead ends

A dead end here is something we thought or tried that turned out wrong, or that was given up. This page is the index.
The notebook's records are history and are not rewritten; where a record stated the belief, it ends with a **Disproved**
or **Given up** line that links back to the entry here. A design that was rejected before anything was built may also
have a Rejected ADR in [the ADRs](../adr/README.md).

Each entry is one line: `<what was thought or tried> -> <what turned out>; <what replaced it> (<records>; <reference
doc and section>)`. The records are the notebook's dated pages and the IDs they carry; the reference doc and section say
how things are now. The entries are grouped by topic, in the order a reader meets the topic.

## Research and sources

What was looked for and not found, or found to be unusable, while the fork was set up.

- No Gaggiuino to GaggiMate conversion guide exists in the places checked, and nobody was found running GaggiMate on a Gaggiuino board (L-132).
- The official Gaggiuino hardware pages were not found by search. The CoffeeHat repo (by the author of the V3 board) is the authoritative hardware source.
- A full-history clone of the GaggiMate repo is about 955 MB (GitHub API `size` of 978,447 KB) and was too slow here. The current tree is about 19 MB.
- Search snippets conflicted about whether "v3" means a socketed or onboard MCU. The schematic settles it for the V3 Eagle file; the owner confirmed their board is socketed.

## The board and the machine

Hardware facts that were assumed and then read off the machine, and the way back to Gaggiuino.

- The V3's ADC might be an ADS1115 rather than the ADS1015 its design names (R-02) -> the boot check timed a conversion at the slowest data rate at 7,849 to 7,856 us on the owner's board: an ADS1015 (L-155; hazard-log.md, former risk entries; gaggiuino-v3-board.md 7.2)
- <a id="de-u4-marking"></a>Reading the marking on U4 to settle which ADC it is (Q-01) -> dropped: the owner chose not to open the board, and the conversion time settled it (#190; gaggiuino-v3-board.md 7.2)
- The loader README's warning that headless modules have flash-encryption keys burned in and refuse an unencrypted image would stop GaggiMate on the owner's module -> Secure Boot and flash encryption are off on it (`SPI_BOOT_CRYPT_CNT` 0, key blocks empty; esptool, L-157) (module.md section 1; lab notebook 2026-12-06, L-157)
- <a id="de-sd-mmc"></a>Reading the module's SPI-wired SD breakout through `SD_MMC` in 1-bit mode -> the card does not start (`sdmmc_init_ocr: send_op_cond (1) returned 0x107`, L-157); profiles and shot history stay in LittleFS on flash, and the SPI-mode fallback is shelved (#113) (module.md section 3.2; hazard log R-19)
- <a id="de-dfu-flashing"></a>Flashing the BlackPill over its ROM's DFU mode (hold BOOT0, tap NRST; a DFU driver; the BlackPill perhaps out of its socket), as planned for T-11 and T-12 -> the owner's ST-Link over SWD is used, wired to the BlackPill in its socket, and no DFU driver is needed (at-the-machine.md sections 3 and 4; notebook: the first-session hand-off, 2026-12-06; L-155; #197)
- <a id="de-rollback"></a>Keeping a way back to Gaggiuino: a full-flash backup of the module's Gaggiuino image before the first GaggiMate write (T-11), the exact Gaggiuino STM32 release file, and a read of the BlackPill over DFU (T-10 step 5, T-11 step 4; PLAN section 6, phase 3) -> none was kept: the owner skipped T-11 and the module's flash was erased; a rollback installs a current Gaggiuino release on the BlackPill and reinstalls the third-party loader on the module (T-11, R-21; module.md section 1; rollback.md 1; notebook: the first-session hand-off, 2026-12-06)

## The STM32 port

The controller firmware built for the BlackPill, and how it talks to the module.

- The STM32 shim as a library in `lib/` -> PlatformIO offered it to every ESP32 env, where its `freertos/*.h` shadowed ESP-IDF's and broke them; moved under `fork/stm32/lib/`, added only by the STM32 envs (stm32-port.md 2.1 and 8; notebook: "STM32 port: the doc's header", old section 4 item 6)
- An ESP32 adapter config for the V3 board (`GAGGIUINO_V3_ESP`) with two envs of its own -> removed on 2026-12-06 and shelved; `-DGAGGIUINO_V3` now means the STM32 build only and stops with `#error` without `GM_PLATFORM_STM32` (notebook: "STM32 port: the doc's header")
- <a id="de-uart-ota-receiver"></a>Building upstream's full UART OTA receiver on the STM32 (6 KB task stack, 2 KB queue, two 1 KB buffers) -> every update was refused anyway; replaced by a receiver that only refuses, with the same answers and no task (T-07; notebook: "STM32 port: flash and RAM measurements"; stm32-port.md 6.6)
- `if (!Serial)` to see whether a USB host is there -> `USBSerial::operator bool()` sleeps 10 ms per call; `Serial.dtr()` instead (notebook: "STM32 port: independent review", finding 5)
- Setting `USB_MANUFACTURER` and `USB_PRODUCT` in the env -> the core never reads them; it reads `USB_MANUFACTURER_STRING` and `USB_PRODUCT_STRING` (T-07; stm32-port.md 2.6)
- Blocking writes to USB CDC from several tasks -> `USBSerial::write()` spins while the queue is full, so a paused terminal could hold a task until the task watchdog stopped the controller; replaced by the one non-blocking writer (T-17, L-149; stm32-port.md 5)
- Treating a backward step of `micros()` as a 32-bit wrap in the 64-bit clock -> it is a ~1 ms step with SysTick masked, and the wrap would have given `DimmedPump` an `elapsed` of ~4295 s (notebook: "STM32 port: independent review", finding 1; stm32-port.md 6.1)
- Estimated free heap of 58 to 66 KB at idle (DERIVED from the source) -> measured 41.2 to 41.4 KB on the owner's board; the estimate was wrong, the margin still wide (L-155, notebook; faults-and-watchdog.md 8.3)
- <a id="de-baud-460800"></a>Fearing that 460800 baud fails on J1, as on the other STM32 port of GaggiMate -> it worked on the owner's cable and module; the 115200 fallback was not needed (L-156, L-157, notebook; stm32-port.md 6.3)

## Faults and watchdogs

The stops, the watchdogs and the heater-rise check: designs that were weighed and not built, and what was built and then changed.

- Reloading `IWatchdog` from the loop task alone -> a dead heater, thermocouple, ADC or pump task went unnoticed while the loop ran; replaced by the task watchdog (T-05; notebook: "STM32 port: independent review", finding 11; stm32-port.md 4.3)
- Keeping the STM32 core's and STM32duino FreeRTOS's fault handlers -> they blink `LED_BUILTIN` (PC13, the valve SSR) or spin with every output at its last level; replaced by the fail-safe stop (T-04; L-142; stm32-port.md 4.2)
- <a id="de-fault-stack"></a>Fault vectors that restart the main stack at its top before calling the stop (T-04) -> that overwrites a frame a fault inside an interrupt stacked near the top; replaced by a 512 B stack of their own, `gm_fault_stack` (faults-and-watchdog.md 2.4)
- <a id="de-stack-watermark"></a>Stack margins read with `uxTaskGetStackHighWaterMark()` -> it reads a stack from `pxStack` up and would read the running task's MPU guard; replaced by `vTaskGetInfo()` and a scan from above the guard (faults-and-watchdog.md 8.1)
- `uxTaskGetSystemState()` for the diagnostics -> it measures every stack with the scheduler suspended; never used (faults-and-watchdog.md 8.1)
- Unused interrupt vectors left at the startup file's `Default_Handler` loop -> an interrupt enabled without a handler spun at interrupt level with the outputs at their last level until the watchdog reset, leaving no trace; the 32 vectors now end in the fail-safe stop (faults-and-watchdog.md 2.3)
- A `.noinit` RAM section to keep the post-mortem record across the reset -> the variant's linker script has none and the heap starts right after `.bss`; the RTC backup registers are used (faults-and-watchdog.md 5.1)
- Zero-cross option (a), Gaggiuino's hardware timer ending every gate pulse 5 or 6 ms after its edge -> not chosen: it changes the daily pump drive, needs a fork of PSM, and the triac's latching margin with the pump's load is unknown (faults-and-watchdog.md 6.2; [ADR 32](../adr/0032-no-per-edge-timer-for-the-pump-gate.md))
- Zero-cross option (c), the timer and the watchdog together -> not chosen: (a)'s change for about 20 ms less, about one pump stroke (faults-and-watchdog.md 6.2; [ADR 32](../adr/0032-no-per-edge-timer-for-the-pump-gate.md))
- A first version of the zero-cross rule took a single edge for mains -> the BlackPill sim's stray edge at PSM's set-up made it report a fault at the first pump request on the no-mains bench; mains now needs two edges no more than 25 ms apart (notebook 2026-12-09; faults-and-watchdog.md 6.3)
- Heater-rise check as Marlin's two checks unchanged -> a heating watch started only by a setpoint change misses a sensor that comes off a boiler already at temperature, and the below-target check trips on every long shot, flush and steaming session (faults-and-watchdog.md 7.6)
- Heater-rise check as an energy balance -> needs each machine's heater wattage and boiler heat capacity and the heat lost to water and steam, which the controller does not measure; a wrong value stops the machine in normal use (faults-and-watchdog.md 7.6)
- Heater-rise check as a limit on the time at full output -> steaming or back-to-back shots run at full output for minutes, so the stop would come minutes late (faults-and-watchdog.md 7.6)
- Holding the heater-rise check off without mains (the zero-cross count) -> the count is taken once at boot, a boot without mains followed by mains has been seen (L-172), and a dead zero-cross circuit would switch the check off for good (faults-and-watchdog.md 7.6)
- The heater-rise check on the module -> its stop would depend on the link and on the module running (faults-and-watchdog.md 7.6)
- Closing the latch window by letting each later trip stop the outputs again -> closes it only at the next trip (30 s for the rise check) and needs lines inside the stock `thermalRunawayShutdown()`; re-checking `errorState` in every handler, or a critical section around each, needs lines in upstream's handlers; the loop-pass latch hold was built instead (faults-and-watchdog.md 7.3)
- <a id="de-heater-rise-armed"></a>The heater-rise check armed in the shipped builds (T-77) -> switched off and shelved by the owner on 2026-12-09; its limits were never tuned on the machine (ADR 26; faults-and-watchdog.md 7.2)

## Firmware updates

Updating the module over Wi-Fi and the BlackPill through the module: the first design (the bootloader and slots, numbered 13.x in the former STM32-PORT.md) against what the bench and the reviews found.

- Reaching the F411's ROM bootloader over J1 to update the BlackPill through the module -> its USART2 is only on PD5/PD6, which the 48-pin F411CE lacks, and the module cannot drive BOOT0 or NRST; a bootloader of the fork's own instead (L-164, elsewhere: firmware-update.md)
- Updating the module and the BlackPill with upstream's web UI update as it is -> the stock headless image has upstream's pins (UART 43/44, SD 39 to 42) and would cut the link, and upstream's controller image is an ESP32 image that the STM32 refuses; the fork's module env overrides the release URL and image name and brings the controller along itself (L-138, R-17; architecture/gaggimate.md 5)
- The bootloader answers both copies of a chunk whose answer waited on an erase (design 13.6 step 3) -> a second answer would be taken by upstream's sender for the next chunk's; requests that arrive while the flash is busy are dropped and the first copy is answered (firmware-update.md 7.5 step 3; notebook "SQ-02 stage 2 as built")
- The waiting bootloader's 30 s give-up counts keepalives (design 13.7) -> a module that stays connected but sends nothing would keep the machine stopped until a power cycle; the give-up counts update requests only (firmware-update.md 7.7; notebook "SQ-02 stage 2 as built")
- The module sends with upstream's `UartOtaSender::run()` (design 13.9 step 5) -> its private callback keeps 6 B of each answer, too little for `INFO`, and changing it would move lines in a stock-build file; `ControllerSlots` does its own stop-and-wait with the same numbers (firmware-update.md 8; notebook "SQ-02 stage 2 as built")
- Before starting a slot the bootloader switches back to the HSI and resets USART, DMA and CRC (design 13.4) -> unnecessary: the update mode, the only user of the crystal, USART2 and DMA, always ends in a reset; `startSlot()` resets only the CRC unit and SysTick and clears the NVIC (firmware-update.md 5.5)
- The bootloader keeps its vector table in RAM during the update (design 13.6 step 5) -> the vector table stays in flash; the bootloader enables no interrupt, so only a fault would read it (firmware-update.md 7.5 step 5)
- An update while the newest image runs on trial may erase the only confirmed image, accepted as a window (design 13.10) -> a real risk found by the first whole-fork review; the module switches back to the confirmed build first (Revert) and bootloader v3 refuses such a `BEGIN` (firmware-update.md 7.2, 8.1 step 4; T-58 in architecture/firmware-update.md 8.1 and 8.3)
- The startup mode applied as upstream does, before the update check -> with startup mode Brew the update waited for Standby, up to the 15 min standby timeout; the startup mode now waits for the check (firmware-update.md 8.3; notebook "SQ-02 stage 3, the bench" and "T-35")
- The module's rejection note counted boot words as failed trials -> it said 2 after 3 crashes, because the crash that rejects is written as the rejected word; `failedTrials()` counts it (firmware-update.md 8.6; notebook "SQ-02 stage 3, the bench")
- Every Standby during the install kept the held startup mode -> the owner's Standby in the web UI was undone when the check ended; only the Standby that follows the install's own link loss keeps it now (firmware-update.md 8.3; notebook "T-35")
- The follow-up asks `INFO` every second for 5 minutes -> every request restarts the bootloader's 30 s give-up, so a bootloader waiting after a failure stayed in update mode about 5.5 minutes with the machine stopped; the follow-up sends `ABORT` or pauses 40 s (firmware-update.md 8.4; notebook "T-37")
- A busy refusal or a refusal for no activation left ends the check until the next start -> the busy controller became idle 20 s later with nobody asking again, and the spent slot was asked again at every power-on; the module retries for about two minutes and sends into a spent slot once (firmware-update.md 8.2, 8.5; notebook "T-76")
- A refused switch back ends the check with no follow-up -> the bootloader kept the machine stopped for its 30 s at every start; the follow-up now watches the trial's slot and its `ABORT` restarts the trial at once (firmware-update.md 8.1 step 4, 8.4; notebook "T-79")
- A T-12 test-fault build crashes a trial at every boot -> it skips the fault when the boot finds a post-mortem record, so the trial crashed once and confirmed; `GM_STM32_TEST_FAULT_EVERY_BOOT` was added (firmware-update.md 11.8; notebook "SQ-02 stage 3, the bench")
- The fork's own suites (`test_boot_link`, `test_boot_receiver`, `test_uart_ota_slots`) guard the J1 wire format -> they test the bootloader's copy of the rules and never compile upstream's transport, so a changed channel number, keepalive flag or length left them all passing; `test_frozen_link` compiles upstream's `UartTransport.cpp` against recorded bytes (firmware-update.md 10; notebook L-170)
- <a id="de-slot-confirm"></a>The slot confirm takes the module's last ping from `lastPingTime` -> a reconnect resets `lastPingTime`, so a reconnect alone could confirm a trial; it now counts only a message from the module (`lastModulePingTime`) (firmware-update.md 6; notebook L-187)
- <a id="de-startup-hold-limit"></a>The startup-mode hold's 60 s limit applies during an install -> it could apply the held mode to whichever build answered first; from `ACTIVATE` or `BEGIN` until an application answers the mode stays held (firmware-update.md 8.3; notebook L-187)

## The module and GaggiMate

The display firmware (upstream's GaggiMate on the module) and how the V3 build selects its board.

- "Headless" GaggiMate read as a controller-only mode that runs without a display -> it is the display firmware without a screen; the controller has no standalone mode (heaters stay off until the display sends `HeaterSettings`, and the 20 s link-loss stop), so a headless setup is still two boards (L-107; architecture/gaggimate.md 1.2 and 4)
- Letting upstream's board autodetection find the Gaggiuino V3 -> the V3 has no GaggiMate ID divider on GPIO40/GPIO11, so detection would restart forever; the V3 build skips it and takes its fixed config after a hardware check (L-112, ADR 8; architecture/gaggimate.md 3.2 and 3.3)
- <a id="de-hardware-check"></a>The boot-time hardware check in place of board detection in the V3 build (ADR 8, L-129) -> it added no safety: a dead amplifier trips the sensor-error cut-off, a dead ADC at boot restarts the board through the task watchdog (one that dies later trips the stale-pressure stop), and the check only turned either into a restart loop; removed with #231 (ADR 30, #238; gaggiuino-v3-board.md 9)
- Adding the V3 `ControllerConfig` unguarded -> its `std::string` constructor put it into the stock controller image (+436 B flash, +320 B RAM); it sits behind `#ifdef GAGGIUINO_V3` (L-125; architecture/gaggimate.md 3.3, lab notebook 2026-12-05)
- A USB cable from the BlackPill's USB-C to the module's native USB port, to carry the controller's log and commands -> rejected before anything was built: the ESP32-S3 would have to be a USB host (Arduino-ESP32 has no ready serial class for it), the cable would join the two boards' 5 V lines, and it still could not flash the BlackPill (the ROM USB bootloader needs BOOT0 held at reset); a third J1 channel was built instead (SQ-03 #88 section 2.1; L-161 in lab-notebook/2026-12-07.md; remote-log.md section 2; remote-log.md section 1 keeps the reason in one sentence; [ADR 31](../adr/0031-no-usb-cable-between-the-boards-for-the-log.md))
- First reading of the T-20 restart finding: the controller's start-up order (UART link up ~1 s before the outputs) kept the heater setpoint at 0 -> the module switches itself to Standby on every link drop, and its re-sends cover the gap (L-157, notebook)
- <a id="de-heater-wattage-hash"></a>Leaving `heaterWattage` out of the machine profile's hash to avoid the reload prompt -> not enough, the revision is hashed too; the Gaggia Classic profiles went back to upstream's revision 1 (T-28, L-191, notebook)

## Releases

How the fork's builds are named, published and installed.

- <a id="de-no-releases"></a>No tags and no releases, both boards flashed over the ST-Link and USB, builds named only by their commit `v0.0.0-g<sha>` (Q-15, D-14, 2026-12-07; the local tag `v1.10.0-gaggifree1` deleted unpushed) -> replaced on 2026-12-08 by releases on the fork that the module installs over Wi-Fi, with the tag scheme chosen before ([ADR 17](../adr/0017-the-module-updates-over-wi-fi.md); notebook: the first-session hand-off, "Parked decisions", and L-166; ADR 14, ADR 17; releasing.md 3.1)
- <a id="de-nightly"></a>Publishing fork builds as the rolling `nightly` pre-release for the module's nightly channel (`release_fork.sh --nightly`) -> two untagged builds order by the text of their hashes, not by age, and a module switched back to `latest` took only the next release; the nightly mode was removed (T-60) and test builds are installed by their tag (L-174, L-177, L-184; ADR 19; releasing.md 2.3, 9.2)
- Release tags with a dot before the build number (`-gaggifree.1`) -> the module's parser splits on dots, so `-gaggifree.1` and `-gaggifree.2` compare equal and no update would be offered; `N` is glued to the word (releasing.md 9.1)
- The fork's own patch numbers (`v1.10.1`) as release names -> they clash with upstream's patch releases and stop saying which upstream a build is on; `-gaggifree<N>` instead (releasing.md 9.1)
- A bare commit hash as the version of untagged builds -> `from_string()` needs two dots and throws `std::out_of_range`, which would restart the module at every boot; `v0.0.0-g<sha>` instead (L-166, notebook; releasing.md 3.2)
- Upstream's `build.yml` and `build-nightly.yml` as the fork's release pipeline -> they sign with a key the fork does not have, build upstream's images and push to upstream's update server; disabled on the fork, a local script instead (releasing.md 8.3, 9.3)
- Upstream's `scripts/release.sh` for the fork's releases -> it refuses `v<digits>` tags; not used (releasing.md 9.3)
- Expecting a failing `build.yml` run on the fork's first pushed tag (T-03's note) and "Actions are off" (HANDOVER) -> both out of date by 2026-12-08: Actions are on, upstream's publishing workflows are disabled, and a pushed tag starts two read-only runs (L-177, notebook 2026-12-08; releasing.md 8.3)
- The release asset `controller-stm32-blackpill-firmware.bin`, the controller without the bootloader at `0x08000000` -> dropped once the BlackPill ran the bootloader and slots (T-32): written over the ST-Link it would remove them; releases carry the bootloader and slot A instead (releasing.md 8.1)

## The PC, CI and reviewers

The owner's Windows PC, the build tools, the CI jobs and the review that gates a merge.

- Prefixing `CC` and `CXX` with ccache to cache PlatformIO's compiles on Windows -> SCons moves a long command into an `@file` and keeps only the first word, so ccache gets `@file` as the compiler; the hook wraps SCons' `SPAWN` instead (environment.md 2.7)
- Calling ccache by its full path in front of each compile command -> long commands go past cmd.exe's length limit; the hook runs `ccache <command>` from PATH (environment.md 2.7)
- Pointing `PLATFORMIO_EXTRA_SCRIPTS` at the hook inside a checkout -> the variable applies to every PlatformIO run on the PC, so a checkout on a branch without the file, or a moved one, would break them all; the hook is copied into the cache folder (environment.md 2.7)
- Separating several `PLATFORMIO_EXTRA_SCRIPTS` entries with a comma -> PlatformIO splits that variable at new lines only, so a comma glues two names into one; one entry per line (environment.md 2.7)
- A ccache `base_dir` wider than the main checkout's folder, such as the user profile -> ccache would rewrite paths beyond the project's own files (`~\.platformio`); the narrowest folder that holds every worktree (environment.md 2.7)
- More PlatformIO build jobs to speed up builds -> PlatformIO already runs one job per core; more do not help (notebook "Build speed: options looked at and not done", 2026-12-08)
- clang-format 21 or later, or VS Code's bundled 23.x -> `.c` files miss the `Language: Cpp` section of `.clang-format` and are reflowed to 80 columns; 20.1.8, which leaves 369 of upstream's 376 C/C++ files unchanged, is pinned (environment.md 2.4)
- Upstream's `scripts/format.sh` for the fork's formatting -> it reformats files it means to exclude and skips `fork/` and `test/`; `git clang-format` on the changed lines instead (environment.md 2.4; AGENTS.md, Commands)
- Exporting `MSYS_NO_PATHCONV=1` for a whole Git Bash shell -> scripts that pass `/c/...` paths to Python, such as `scripts/build_webui.sh`, fail with `C:\c\...`; set it for one command only (environment.md 2.8)
- A stand-in `intelhex` module on `PYTHONPATH` so that PlatformIO's esptool 4.9.0 would start -> replaced by installing esptool's packages (`intelhex`, `cryptography`, `ecdsa`, `PyYAML`, `bitstring`, `reedsolo`) into the Python PlatformIO runs from (troubleshooting.md section 5.4; environment.md, L-160; lab notebook 2026-12-06, L-157)
- <a id="de-one-sim-job"></a>One CI job for the whole BlackPill sim suite -> 11 to 14 minutes on 2026-12-09, up to 19 on busy runners; two shards on two runners since T-98 (environment.md 4.2; notebook "The BlackPill sim's CI job: run times")
- CodeRabbit as the approving reviewer in the merge gate -> its check is green whether or not it objects, it cannot approve a change to its own settings, and reviews took many rounds; replaced by the Claude review (L-183, development/environment.md section 4.3; ADR 21)
- A local CodeRabbit CLI review before pushing larger changes (#20, 2026-12-08) -> CodeRabbit's trial ran out and the Claude review replaced it; the local review now runs the Claude review's rules through the `claude` CLI (environment.md 4.3; notebook "CodeRabbit as the required reviewer"; ADR 21)

## Testing and the simulators

The host tests, the display simulator and the BlackPill simulator.

- Checking every CPU write to flash in the BlackPill sim's flash model, by marking all of flash for bus access at all times -> the boot ran about four times slower (30 s of virtual time in 202 s instead of 51 s); flash is marked only while the flash interface is unlocked, and a write while it is locked lands unchecked (troubleshooting.md section 4.7; fork/sim-stm32/README.md, Known gaps; lab notebook 2026-12-08, L-181)
- Reading firmware state (BKP18R) in a Robot test after a pause of the log tester -> the test passed alone and failed in a full run, because the pause lands late or not at all; tests take values and times from the hook lines (troubleshooting.md section 4.8; lab notebook 2026-12-08, L-181)
- Replacing an entry of Renode's stock STM32F4 platform, taken with `using`, from the fork's own platform file -> Renode allows one declaration per name across the whole hierarchy; `fork/sim-stm32/blackpill_f411ce.repl` is the whole F411 description instead (troubleshooting.md section 4.7; lab notebook 2026-12-08, L-181)
- Coupling the display simulator to the BlackPill sim (SQ-07 stage 5), which would tie a run to the wall clock and need a quiet PC -> shelved (T-75, #167) (fork/sim-stm32/README.md)
