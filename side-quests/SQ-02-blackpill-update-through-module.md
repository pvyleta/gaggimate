# SQ-02: Update the BlackPill through the module

| | |
|---|---|
| Status | idea |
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
- The chip's ROM serial bootloader listens on USART1, PA9/PA10, which the PCB brings out on
  J27, not on USART2 (PA2/PA3), which J1 and the module use (LEDGER section 2.3). UNVERIFIED for
  the ROM side: from ST's AN2606 as remembered, to be re-read in stage 0. Either way the module
  cannot hold BOOT0 or NRST, and rewiring is out (PLAN section 1).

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
- Versions: both boards stamp `git describe` (T-22). The module's parser orders the fork's tags
  `v<X.Y.Z>-gaggifree<N>` correctly (RELEASES.md section 2). VERIFIED (host compile of the
  module's own parser).
- Recovery stays outside anything we flash: the ROM USB bootloader (BOOT0 at reset) and SWD over
  the ST-Link work whatever the flash holds; the chip is at RDP level 0 (L-155). DERIVED.

### 2.3 Sizes

- Application today: 157,028 B flash, 24,460 B RAM (HANDOVER section 2). VERIFIED (build).
- F411 flash sectors: four of 16 KB, one of 64 KB, three of 128 KB (`0x08000000` to
  `0x0807FFFF`). DERIVED (reference manual RM0383; to be re-read in stage 0).

## 3. The idea

The module carries the BlackPill firmware built from the same commit as itself. When the
controller reports a different version, the web UI's existing "Update Controller" button lights
up. One click sends the image over J1; the BlackPill keeps heater, pump and valve off, stores
the image, checks it, and installs it at the next reset through a small bootloader of its own.
If anything goes wrong it ends on the old firmware, or in the bootloader waiting with the
outputs off for the module to try again.

Details:

- **Flash layout** (a proposal): sector 0 (16 KB) for the bootloader; sectors 1 to 5 (240 KB at
  `0x08004000`) for the application, linked there with `VTOR` set; sectors 6 and 7 (256 KB at
  `0x08040000`) for the incoming image.
- **Who receives the image** (Q1): either the running application writes it into sectors 6 and
  7 and the bootloader copies it after a reset, or the application only reboots into the
  bootloader, which receives the image itself over USART2 with no RTOS and the outputs off.
- **Image header:** magic, length, check value (the protocol already sends MD5), version. The
  bootloader starts an application only if its check passes.
- **Module side:** bundle the STM32 image into the module's build at build time (as the web UI
  is), compare its version with the one the controller reports, set `controllerUpdateAvailable`,
  and send the bundled image with upstream's sender. This replaces `GM_OTA_NO_CONTROLLER_UPDATE`
  for `env:display-headless-n16r8` only. The module never downloads a controller image and
  never sends anything but its bundled one.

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

### Stage 1: Bootloader and relinked application

- **Needs:** stage 0; owner connects the ST-Link, machine unplugged from mains.
- **Do:** a bootloader build that drives the four outputs off first, checks the application and
  starts it; the application linked at its new address; host tests for the image check. Flash
  both over the ST-Link.
- **Done when:** the application boots through the bootloader, the controller log shows the
  normal boot, and the T-15 post-mortem still reports a deliberate fault.

### Stage 2: Receiver and module side

- **Needs:** stage 1.
- **Do:** the STM32 receiver in place of the refusal (under `GM_PLATFORM_STM32`), the bundled
  image in the module's build, the version comparison and `controllerUpdateAvailable`; host
  tests where the logic allows. Build all envs; the stock `controller` stays unchanged.
- **Done when:** both builds pass, the host tests pass, and the module's image holds the
  controller image of the same commit.

### Stage 3: Bench

- **Needs:** stage 2; owner at the machine, mains unplugged; ST-Link wired for the SWD poll.
- **Do:** flash an older controller over the ST-Link, update it from the web UI, then interrupt
  updates on purpose (module held in reset mid-transfer, power cut mid-erase and mid-copy) while
  `scripts/bench/outputs_poll.tcl` watches the four outputs.
- **Done when:** the web UI update installs, the System page shows the same version for both
  boards, every interrupted update ends with the outputs off and the controller on a valid
  image or waiting in the bootloader, and RELEASES.md, STM32-PORT.md and HANDOVER describe the
  new path.

## 5. Risks and limits

- **Outputs.** Heater, SSR2, pump and valve stay off for the whole update and from the first
  instruction of the bootloader (`GaggiuinoV3Outputs.h`); the pins float only for the
  microseconds before that, as today (R-07). An update starts only from the owner's click, with
  the machine in Standby. The thermal-runaway and link-loss stops are not touched.
- **Erase stalls.** Erasing a 128 KB sector stalls every flash read on this single-bank chip,
  so every task and interrupt stops for the erase (about 1 to 2 s per sector, Q2). That
  collides with the task watchdog (1 to 2 s per task), the UART receive buffer (4 KB, about
  90 ms at 460800 baud) and the module's 1.5 s retransmit, where a repeated `BEGIN` restarts the
  update. The design must settle all three, for example by erasing before answering `BEGIN`
  with the sender's timeout raised for this env only, or by receiving in the bootloader.
- **The bootloader is the one part the link cannot fix.** Keep it small, give it host tests,
  and update it only over the ST-Link.
- **Recovery needs the machine open.** If both the application and the bootloader fail, only
  the ST-Link or BOOT0 brings the BlackPill back, so stage 3's interrupted updates matter.
- **Both boards must stay in step.** The link protocol is versioned (`proto=` in the logs), so
  the bundled image is always the one built with the module, never a separate download.

## 6. Open questions

1. Q1: does the application or the bootloader receive the image? Agent proposes in stage 0,
   owner decides.
2. Q2: sector erase and word-program times for this chip at 3.3 V and the parallelism used
   (RM0383, F411 datasheet). Agent, stage 0.
3. Q3: offer the controller update only on the owner's click (the plan), or also install it on
   its own right after a module update? Owner.

## 7. Log

- 2026-12-07: written from card T-24 at the owner's request; T-24 retired in TASKS.md.
