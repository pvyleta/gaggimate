# SQ-02: Update the BlackPill through the module

| | |
|---|---|
| Status | done 2026-12-08: stages 0 and 1 on 2026-12-07 (stage 1 benched, T-30); stage 2 built 2026-12-08 (T-31); stage 3 benched on the machine off mains 2026-12-08 (T-32, L-171) ([STM32-PORT.md 13.15 to 13.17](../STM32-PORT.md)). The module now updates the BlackPill at start |
| Opened | 2026-12-07 (was card T-24 in TASKS.md) |
| Owner at the machine | stages 1 and 3 (ST-Link and bench, mains unplugged) |
| Touches | controller firmware (`controller-stm32-blackpill` and a new bootloader build), module firmware (`display-headless-n16r8`), both behind build flags; no web UI change |

## 1. The question

The owner wants to update only the module, over USB or later from the web UI, and have it
bring the BlackPill to the matching firmware over the existing J1 cable. Today the BlackPill is
flashed over the ST-Link from a PC, with the machine unplugged and opened up or with the
ST-Link left wired in. Owner, 2026-12-07: "can I do that by just loading the display, and
would the display be able to update the stm?"

## 2. What we know (2026-12-07)

### 2.1 Why it does not work today

- The STM32 build refuses every update: `UartOtaReceiverStm32.cpp` answers each request with a
  refusal and keeps no task or buffers (T-07, LEDGER L-150). VERIFIED (code).
- The module never offers, reports or sends a controller update: `GM_OTA_NO_CONTROLLER_UPDATE`
  in `env:display-headless-n16r8` (T-02, L-145). VERIFIED (code).
- The STM32F411CE has 512 KB of flash in one bank (read over SWD, L-155) and no bootloader of
  ours: the application starts at `0x08000000`, so it cannot overwrite the program it runs
  from. VERIFIED (chip read, linker script).
- The chip's ROM serial bootloader listens on USART1 (PA9/PA10), which the PCB brings out on
  J27, and on USART2 only on PD5/PD6, which the 48-pin F411CE does not have. J1 and the module
  use USART2 on PA2/PA3. So the module cannot reach the ROM bootloader, and it cannot hold BOOT0
  or NRST either; rewiring is out (PLAN section 1). VERIFIED (AN2606 Rev 71, F1, LEDGER L-164).

### 2.2 What already exists and can be reused

- Upstream's display-to-controller transfer over the UART link: stop-and-wait, `BEGIN` (size and
  MD5), `DATA` (offset and up to 1 KB), `END`, `ABORT`
  (`lib/NanoPbComm/src/uart/UartOta.h:7-19`). The sender waits 1.5 s for each response and 10 s
  for `END`, and retransmits on timeout (`UartOtaSender.h:30-31`); a repeated `BEGIN` restarts
  the update. VERIFIED (code).
- The module keeps a controller image at `/board-firmware.bin` in LittleFS before it sends it
  (`lib/OTA/src/ControllerOTA.h:9`). VERIFIED (code).
- The web UI already has an "Update Controller" button, enabled by `controllerUpdateAvailable`,
  and shows the controller's version (`web/src/pages/Settings/tabs/SystemTab.jsx`). So no web
  UI change is needed (side-quest rule 1). VERIFIED (code).
- Versions: no tags (D-14). The fork's builds are stamped `v0.0.0-g<sha>[-dirty]` (L-166), so
  versions only compare for equality, which is what D1 needs ("different", section 8.1). Two
  limits: the controller's version reaches the module cut to 23 characters (`SystemInfo.version`,
  24 bytes; the commit stamp fits), and two builds of one commit with different uncommitted
  changes both read `-dirty`. VERIFIED (host compile of the module's own parser; versions read
  from the live module, L-166).
- Recovery stays outside anything we flash: the ROM USB bootloader (BOOT0 at reset) and SWD over
  the ST-Link work whatever the flash holds; the chip is at RDP level 0 (L-155). DERIVED.

### 2.3 Sizes

- Application today: 157,028 B flash, 24,460 B RAM (HANDOVER section 2). VERIFIED (build).
- F411 flash sectors: four of 16 KB, one of 64 KB, three of 128 KB (`0x08000000` to
  `0x0807FFFF`). DERIVED: ST's usual F4 layout; RM0383 could not be fetched in stage 0 (over the
  fetch tool's 10 MB limit), and the ST-Link log in stage 1 will show the addresses.
- Erase and write times (Q2): a 128 KB sector takes 1 s typical, 2 s at most; one word 16 to
  100 us. VERIFIED (datasheet DS10314 Rev 8, Table 45; all figures in LEDGER L-165).

## 3. The design

Stage 0 (2026-12-07) wrote the design out in [STM32-PORT.md section 13](../STM32-PORT.md). It
builds on the owner's decisions in section 8.1 and replaces the button and staging plan that
stood here before. In short:

- A bootloader of our own in sector 0 (16 KB), written only over the ST-Link. Its first
  instructions drive heater, SSR2, pump and valve off.
- Two slots that run in place: A (sectors 1 to 5, `0x08004000`) and B (sectors 6 and 7,
  `0x08040000`). Each slot has a 512 B header in front of its vector table. The header holds
  magic, sequence number, size, CRC-32, MD5, version, and write-once words for boots, confirm,
  reject and activation.
- At each reset a pure function, `decide()`, picks the newest valid slot that is not rejected.
  A new image runs on trial. Three watchdog resets, or ten boots without a confirm, reject it,
  and the other slot runs again. Power cuts never count as failures.
- The application confirms its slot after 60 s of healthy running with the module's pings
  arriving. That word is the only flash write the application ever makes.
- On `BEGIN` the application resets into the bootloader without answering. The bootloader
  answers the module's retransmitted `BEGIN` and takes the transfer with upstream's protocol.
  It erases each sector as the data reaches it, and treats a repeated `BEGIN` as a duplicate,
  which also resumes a transfer after a module restart. It runs from RAM, so its keepalives go
  on during an erase.
- New requests `INFO` and `ACTIVATE`. At start the module compares MD5s, not versions. It sends
  the build for the free slot, switches back with `ACTIVATE` when the free slot already holds a
  confirmed copy, and never resends a rejected image.
- The module carries both slot builds of its own commit, embedded the way the web UI is. The
  build refuses images from another commit. No web UI change.

Section 13.14 lists the numbers and the one change to existing code (the T-15 post-mortem) that
the owner should confirm.

## 4. Stages

Rule 4 of the side-quest README applies: stages 1 and 2 change firmware, so each gets a T-card
in TASKS.md before it starts.

### Stage 0: Design

- **Needs:** nothing at the machine.
- **Do:** write a new STM32-PORT.md section: the layout, Q1 decided, the image header, the
  timings against the protocol's timeouts (Q2), the task watchdog and the outputs during the
  update, and every failure case with how it ends (transfer cut, module reset, power cut during
  erase, write or copy, bad image, version mismatch after install). Re-read AN2606 and RM0383
  for the facts in section 2 marked UNVERIFIED or DERIVED.
- **Done when:** the owner has read the design and chosen Q1.
- **Result (2026-12-07):** design written in STM32-PORT.md section 13; Q1 was settled by D2 and
  Q2 by the datasheet. Waiting for the owner to read it and answer Q4.

### Stage 1: Bootloader and relinked application

- **Needs:** stage 0 read by the owner, and a T-card in TASKS.md. The owner connects the ST-Link,
  with the machine unplugged from mains.
- **Do:** `env:stm32-bootloader` with the output-off start, the watchdog, the slot header,
  `decide()` and the start of a slot (STM32-PORT.md 13.3, 13.4, 13.7). The slot builds
  `controller-stm32-blackpill-a` and `-b`, with `slot.bin` for the ST-Link, and the confirm
  (13.5). The post-mortem reads the reset cause from BKP18R (13.8). Host tests for the header and
  `decide()`. Flash the bootloader and slot A over the ST-Link.
- **Done when:** the application boots through the bootloader, the controller log shows the
  normal boot, the slot is confirmed after a minute with the module, and the T-15 post-mortem
  still reports a deliberate fault with the right reset cause.

### Stage 2: Receiver and module side

- **Needs:** stage 1, and a T-card in TASKS.md.
- **Do:** the bootloader's receiver with `INFO` and `ACTIVATE` (13.6). In the slot builds, the
  handler that answers `INFO` and hands `BEGIN` and `ACTIVATE` to the bootloader, in place of the
  refusal. `scripts/build_controller_images.sh`, the module's embedded images and its start-up
  check (13.9, 13.12). Host tests for the receive state machine and `INFO`. Build all envs; the
  stock `controller` stays unchanged.
- **Done when:** all builds pass, the host tests pass, and the module's image holds both
  controller builds of the same commit.
- **Result (2026-12-08, T-31):** built and host-tested, nothing flashed. See STM32-PORT.md 13.16 for what was built and where
  it differs from the design (the 30 s give-up counts update requests only; PA2 driven from the bootloader on; the module does
  its own stop-and-wait with upstream's numbers), and LEDGER L-169 for sizes and tests.

### Stage 3: Bench

- **Needs:** stage 2; owner at the machine, mains unplugged; ST-Link wired for the SWD poll.
- **First (T-31):** the board's bootloader v1 and slot A at `4966f5a` cannot take an update: that slot A ignores `INFO`.
  Flash bootloader v2 and a stage 2 slot A over the ST-Link, then a module built from a later commit (STM32-PORT.md 13.16).
  Also check that the module's link no longer flaps while the bootloader waits (13.16, the T-30 observation).
- **Do:** flash an older controller over the ST-Link, restart the module so that its start-up
  check updates the controller (D1, no button), then interrupt updates on purpose (module held in reset mid-transfer, power cut mid-erase and mid-copy) while
  `scripts/bench/outputs_poll.tcl` watches the four outputs.
- **Also (8.3):** a deliberately crashing image is reverted; power cycles during a trial do not
  revert it; a rejected image is not sent again; a module taken back to an older release
  switches the controller back with no transfer; keepalives continue during an erase.
- **Done when:** the module's start-up update installs, the System page shows the same version
  for both boards, every case in STM32-PORT.md 13.10 that the bench can stage ends as the table
  says, with the outputs off and the controller on a valid image or waiting in the bootloader,
  and RELEASES.md, STM32-PORT.md and HANDOVER describe the new path.

## 5. Risks and limits

- **Outputs.** Heater, SSR2, pump and valve stay off for the whole update and from the first
  instruction of the bootloader (`GaggiuinoV3Outputs.h`); the pins float only for the
  microseconds before that, as today (R-07). An update starts only from the owner's click, with
  the machine in Standby. The thermal-runaway and link-loss stops are not touched.
- **Erase stalls.** Erasing a 128 KB sector stalls every flash read on this single-bank chip
  for 1 s typical, 2 s at most (Q2, LEDGER L-165). Settled by the design (STM32-PORT.md 13.6,
  13.7): only the bootloader erases; it runs from RAM; it erases each sector as the data reaches
  it; a repeated `BEGIN` is a duplicate, not a restart; its own watchdog is set to about 8 s.
  The running application never erases, so its task watchdog never meets an erase.
- **The bootloader is the one part the link cannot fix.** Keep it small, give it host tests,
  and update it only over the ST-Link.
- **Recovery needs the machine open.** If both the application and the bootloader fail, only
  the ST-Link or BOOT0 brings the BlackPill back, so stage 3's interrupted updates matter.
- **Both boards must stay in step.** The link protocol is versioned (`proto=` in the logs), so
  the bundled image is always the one built with the module, never a separate download.

## 6. Open questions

1. ~~Q1: does the application or the bootloader receive the image?~~ The bootloader (D2).
2. ~~Q2: sector erase and word-program times~~ At 32-bit parallelism, 3.3 V: 128 KB sector
   1 s typical, 2 s at most; one word 16 to 100 us (DS10314 Rev 8 Table 45, LEDGER L-165).
3. ~~Q3: on the owner's click only, or on its own?~~ On its own at module start, no button (D1).
4. Q4: the numbers and the one change to existing code in STM32-PORT.md 13.14. They are 3
   failed trials, 10 unconfirmed boots, confirm after 60 s, a 30 s give-up in the bootloader,
   and an 8 s bootloader watchdog; the change is that the T-15 post-mortem reads the reset cause
   from BKP18R in the slot builds. Owner, before stage 1.

## 7. Log

- 2026-12-07: written from card T-24 at the owner's request; T-24 retired in TASKS.md.
- 2026-12-07: design chat with the owner. Q1 and Q3 decided, two-slot rollback chosen,
  controller only. Section 8 holds the decisions, the findings and the stage 0 to-do. No stage
  run; status stays `idea`.
- 2026-12-07: stage 0. The design is in STM32-PORT.md section 13. Q2 was answered from the
  datasheet; F1 and the chip facts went into LEDGER L-164 and L-165. RM0383 could not be fetched;
  the design depends on none of the three points it would settle (13.1). Status `in progress`;
  next, the owner reads the design and answers Q4, then stage 1.
- 2026-12-07: the owner said "continue", taken as the Q4 defaults. Stage 1 started as T-30 and
  paused part-way: `gm_slots_logic.h`, `gm_boot_outputs.h`, `scripts/gm_slot_header.py` and
  `test/test_slots_logic` written, the test not run yet. The header's version field became 64 B
  (STM32-PORT.md 13.3). The handover under the T-30 card in TASKS.md lists what is left.
- 2026-12-07, later: stage 1 firmware finished in a second session (T-30). The bootloader (`env:stm32-bootloader`, 1,844 B),
  the slot builds (`controller-stm32-blackpill-a` and `-b`, with `slot.bin` and an ST-Link upload), the confirm after 60 s
  and the reset cause through BKP18R are built and host-tested (`test_slots_logic`, 30 tests), not flashed. One addition to
  the design: the bootloader also checks the image's vector table (STM32-PORT.md 13.15). Next: the stage 1 bench with the
  owner, under the T-30 card.
- 2026-12-07, evening: stage 1 bench passed off mains (T-30 done, L-168): boot through the bootloader, trial and confirm after
  60 s, `reset=iwdg` through BKP18R after a test fault, outputs low over SWD. The BlackPill now runs bootloader v1 and slot A.
  Next: stage 2 (the receiver in the bootloader and the module's sender), which needs a T-card. Note for stage 2: while the
  bootloader waited with no slot, the module's link state flapped every 1 to 2 s with nothing sent on J1.
- 2026-12-08: stage 2 as T-31: the bootloader's receiver with `INFO` and `ACTIVATE` (bootloader v2), the slot builds' handler,
  `scripts/build_controller_images.sh` and the module's embedded images and start-up check. Built and host-tested, not flashed
  (L-169, STM32-PORT.md 13.16). The link flapping is put down to the floating PA2 (DERIVED); the bootloader now drives it.
  Next: stage 3 with the owner, which first flashes bootloader v2 and a stage 2 slot A over the ST-Link.
- 2026-12-08: stage 3 as T-32, off mains with the owner (L-171, STM32-PORT.md 13.17). Bootloader v2 and slot A `7c487d7` over
  the ST-Link; the link flapping is gone. A module from `8edc163` updated the controller at start and both boards show the
  same version. Interrupted transfers, resets during both erases, power cuts with a half-written slot and during a trial, a
  never-confirmed and a crashing trial, D7 and D8, and no valid slot all ended as 13.10 says, with the outputs off. Not
  staged: power cuts in the single-word writes, bad images, an update during a trial, a hung bootloader. Findings: the
  owner's startup mode Brew delays the update until Standby; the module's rejection note counts 2 failures for 3 crashes.
  Done: a new controller now reaches the BlackPill by flashing the module.
- 2026-12-08: T-35 fixes both findings on the module (L-173, STM32-PORT.md 13.18): the startup mode waits in Standby until
  the start-up check has decided, for at most 60 s, and the rejection note counts the rejecting crash.

## 8. Handover (2026-12-07): decisions and findings

Written at the end of a design chat with the owner, so the next agent can start stage 0 from
here. Where this section and sections 3 to 6 disagree, this section wins (see 8.3).

### 8.1 Owner decisions

- **D1. Trigger (answers Q3).** No button and no web UI change. When the module starts and the
  controller reports a version different from the controller image bundled in the module, the
  module updates the controller on its own. "Different", not "older": a module taken back to an
  older release takes the controller back with it, because both must speak the same link
  protocol. Only while the machine is idle (Standby, no process running), checked by the module
  and again by the controller.
- **D2. The bootloader receives the image (answers Q1).** The application answers nothing to
  `BEGIN`: it switches the outputs off, sets an "enter update" flag in an RTC backup register and
  resets. The bootloader answers the module's retransmitted `BEGIN` and takes the transfer. It
  speaks upstream's UART OTA protocol on USART2 (`UartOta.h`, framing from `UartFraming.h`, reused
  as shared code), so the module keeps upstream's `UartOtaSender`. Only the bootloader ever
  erases flash; the application never does.
- **D3. Two slots that run in place, with trial boot and revert.** The same idea as MCUboot's
  direct-XIP mode with revert, and as the module's own `ota_0`/`ota_1` scheme. Nothing is ever
  copied between slots and the running slot is never erased.

  | Region | Sectors | Address | Size |
  |---|---|---|---|
  | Bootloader, updated only over the ST-Link | 0 | `0x08000000` | 16 KB |
  | Slot A: 512 B header, then the application linked to run there | 1 to 5 | `0x08004000` | 240 KB |
  | Slot B: 512 B header, then the application linked to run there | 6 and 7 | `0x08040000` | 256 KB |

  The 512 B header sits in front of the vector table, which keeps `VTOR` aligned (DERIVED, check
  in stage 0). It holds a magic word (written last, once the image checks out), an install
  sequence number, the size, a CRC-32 (the F411's CRC unit makes the check at every boot cheap),
  the hash the module sent in `BEGIN`, the version string, and write-once flag words: one per
  trial boot, "confirmed", and "rejected" with a reason. Each flag is its own erased word,
  programmed once, so no flag write needs an erase.
- **D4. The bootloader's choice at each reset.** Drive the four outputs off first. If the
  "enter update" flag is set, or no slot is valid, stay and wait for an image with the outputs
  off. Otherwise take the newest valid slot (highest sequence number) that is not rejected. If it
  is confirmed, start it. If not, program the next trial word and start it; once the trials run
  out, mark it rejected and start the other slot. Write this as a pure function with host tests.
- **D5. The application confirms itself** after about 60 s with every task watchdog mark fresh
  and the module's pings arriving. The module pings only when the protocol versions match
  (`src/display/core/Controller.cpp:755`), so a confirmed slot means the pair has worked
  together; no new message is needed. Confirming programs one word in the application's own
  slot header, a stall of microseconds.
- **D6. Only failures count as failed trials.** A trial fails when the reset was an IWDG reset,
  which is how the fail-safe stop and the fault handlers end. Power-on, brown-out and pin resets
  (switching the machine off during the first minute, the ST-Link) do not count, capped at about
  10 unconfirmed boots.
- **D7. No update loops.** The bootloader keeps the rejected image's hash and reason. The module
  reads them with a new `INFO` request and does not send that same image again on its own; it
  logs the rejection instead.
- **D8. Switching back needs no transfer.** If the module's bundled image has the same hash as
  the other slot's earlier confirmed image (for example after the module went back to an older
  release), the module sends a new `ACTIVATE` request and the bootloader makes that slot the
  newest (a spare write-once word in its header).
- **D9. Rollback is controller only.** The owner declined a pair rollback (the module holding back
  its own confirm until the controller confirms). The module's own update and boot path stays as
  upstream has it. Consequence: if the controller rejects a new image, it runs its old slot and
  the module stays on its new release. With an unchanged link protocol the machine keeps working;
  with a changed one the module will not drive the controller, and the machine stays stopped until
  the owner flashes a fixed module or uses the ST-Link.
- **D10. The module carries two controller builds** from its own commit, one linked for slot A
  and one for slot B (about 2 x 160 KB of its 16 MB), embedded in the firmware the way the web UI
  is. It never downloads a controller image. `INFO` tells it which slot is free, and it sends the
  build for that slot.
- **D11. The update path is frozen.** The J1 framing, the OTA channel number, the existing
  commands and the version field of the controller's system info must never change between
  releases, or an old controller cannot be brought up to date. `INFO` and `ACTIVATE` are added as
  new command codes.

### 8.2 Findings

- **F1. The ROM bootloader cannot be reached over J1.** AN2606 Rev 71, section 38, Table 84: on
  the STM32F411xx the system bootloader uses USART1 on PA10/PA9 and USART2 on PD6/PD5. The 48-pin
  F411CE has no PD5 or PD6, and J1 is PA3/PA2. Bootloader version V13.0 (Table 85). So even a jump
  into system memory from the application lands in a bootloader the module cannot talk to. USB
  DFU (BOOT0) and SWD stay the recovery paths. VERIFIED (AN2606 Rev 71). This settles the
  UNVERIFIED bullet in section 2.1.
- **F2. Upstream already keeps recovery open on a protocol mismatch.** The module stops driving a
  controller whose protocol version differs, with the comment that OTA recovery still works
  (`src/display/core/Controller.cpp:1076`). VERIFIED (code).
- **F3. The sender checks the link only before `BEGIN`** (`lib/NanoPbComm/src/uart/UartOtaSender.cpp:66`).
  The transport counts as connected only with keepalives in both directions, so the bootloader
  must send and answer keepalives (format in `UartTransport.cpp`, `sendKeepalive()`), or the
  module will not start a transfer to a controller that has no application. VERIFIED (code).
- **F4. T-15's post-mortem owns BKP0R to BKP16R and clears the RCC reset flags**
  (`src/controller/stm32_postmortem.cpp:29` and `:93`). The bootloader must read the reset flags
  without clearing them, or hand them over, and keep its own flag in BKP17R to BKP19R. VERIFIED
  (code). The slot state lives in flash, not in backup registers, because the backup registers
  may not survive switching the machine off (whether VBAT is battery-backed on the BlackPill is
  UNVERIFIED); the "enter update" flag only has to survive one reset.
- **F5. Existing solutions checked and set aside.**
  - MCUboot: its direct-XIP mode with revert is the idea in D3, but it has no bare-metal STM32
    port upstream, it boots the slot with the higher version number (we need downgrades in step
    with the module), and its serial recovery protocol (SMP) is not the one the module speaks.
    DERIVED (MCUboot docs).
  - OpenBLT: a complete F4 bootloader over UART, but its XCP protocol needs a new sender on the
    module, and it is GPLv3; its host library LibMicroBLT cannot be linked into the CC BY-NC-SA
    firmware. DERIVED (OpenBLT and LibMicroBLT docs).
  - An AN3155 bootloader on PA2/PA3 (ST's OpenBootloader, ported): a standard protocol with PC
    tools, but no F4 release, ST's licence, and a new sender on the module. DERIVED (ST community
    pages).
  - The application receiving into a staging slot (section 3's plan): erasing a 128 KB sector
    stalls the whole single-bank chip for about 1 to 2 s, which stops UART receive, trips the
    module's 1 s link timeout and would make the task watchdog stop the machine, so the safety
    code would have to change. Set aside for D2. DERIVED.
  - Rewriting itself from RAM with no bootloader: a power cut mid-copy leaves only the ST-Link.
    Rejected.
- **F6. Sizes.** The application (157,028 B, HANDOVER section 2) fills about 65 % of slot A
  (240 KB less the header); slot A is the size limit, not 496 KB. The bootloader, with UART,
  protocol, MD5 and the slot logic, is estimated at 6 to 10 KB and must fit sector 0. A transfer
  is estimated at 10 to 20 s at 460800 baud. Estimates only, nothing built or measured.

### 8.3 What this changes in sections 3 to 6

- Section 3: the button, the staging image in sectors 6 and 7 and the copy at reset are replaced
  by D1 to D10.
- Section 4: stage 1 builds the bootloader with the slot logic and links the application for
  both slots. Stage 2 adds the bootloader's receiver, `INFO` and `ACTIVATE`, the module's two
  bundled builds and its start-up check. Stage 3 adds: a deliberately crashing image is reverted;
  power cycles during a trial do not revert; a rejected image is not sent again; a module taken
  back to an older release switches the controller back with no transfer.
- Section 5: the erase stalls no longer touch the running application (D2), except the `BEGIN`
  timing in 8.4 item 3.
- Section 6: Q1 is answered by D2 and Q3 by D1. Q2 is still open.

### 8.4 Stage 0 to-do for the next agent

1. Copy F1 into LEDGER.md (side-quest rule 2) and correct the UNVERIFIED bullet in section 2.1.
2. From RM0383 and the F411 datasheet: sector erase and word-program times (Q2), the `VTOR`
   alignment for this vector table, and how the IWDG behaves once the bootloader has started it
   and the application calls `IWatchdog.begin()`.
3. Settle the `BEGIN` timing. Erasing slot B (two 128 KB sectors) takes longer than the sender's
   1.5 s, the chip cannot receive while it erases, and in upstream's protocol a repeated `BEGIN`
   restarts the update. Options: the bootloader treats a repeated `BEGIN` with the same size and
   MD5 as a duplicate; it erases sector by sector as `DATA` reaches each one; or the sender's
   timeout is raised for this env only.
4. Write the STM32-PORT.md section: the layout, the header format, the boot decision as a pure
   function with a table of cases, the confirm and failed-trial rules, `INFO` and `ACTIVATE`, the
   frozen-path rule (D11), and every failure case with how it ends: transfer cut, module reset
   mid-transfer, power cut during erase, write, header write or confirm, bad image, crash during a
   trial, power cycles during a trial, rejected image, module taken back to an older release.
5. Decide how the build makes the two controller images (the STM32 env linked twice) and how
   `scripts/release_fork.sh` and the module's build pick them up.
6. Replace section 3 with the design, update the index in README.md, add a log line. Stage 0 is
   done when the owner has read the design.

All six were done on 2026-12-07:

1. LEDGER L-164; section 2.1 corrected.
2. The erase and program times, `VTOR` alignment and `IWatchdog.begin()` are in LEDGER L-165.
   Whether a system reset stops the IWDG stays open, because RM0383 was not read. The design
   sets the watchdog up first thing either way, so it does not matter (STM32-PORT.md 13.7).
3. STM32-PORT.md 13.6.
4. STM32-PORT.md 13.2 to 13.11.
5. STM32-PORT.md 13.12.
6. Section 3, the README index and the log.
