# Updating the BlackPill through the module

How the BlackPill's controller firmware is updated over J1 by the ESP32-S3 module, with no cable change: the bootloader
in flash sector 0, the two flash slots and their headers, the trial boot and its revert, the update protocol on J1, and the
module's check at every start. It is for anyone who changes the bootloader, the slot builds, the update protocol or the
module's update code, and for anyone who reads a code comment that points here. How releases carry the builds is in
[releasing.md](../runbooks/releasing.md).

## 1. In brief

### 1.1 In plain words

A small program of the fork's own, the bootloader, takes the first 16 KB of the BlackPill's flash. It is only ever written
over the ST-Link. The rest of the flash holds two copies of the controller firmware, slot A and slot B. At every reset the
bootloader first switches the heater, SSR2, pump and valve off, then picks a slot and starts it.

The module carries the controller builds of its own commit, one linked for each slot. Once after each start it asks the
controller what its slots hold. If the running slot does not hold the module's build, the module asks the controller to
reset into the bootloader, with the machine idle, and sends the build over J1 into the slot that is not running. The
bootloader then starts the new build on trial. After a minute of healthy running with the module, the new build confirms
itself. If it crashes three times, or does not confirm itself within ten boots, the bootloader goes back to the other slot,
which nothing touched.

### 1.2 The design's decisions

The owner's decisions D1 to D11 and the findings F1 to F6 behind this design are in SQ-02 section 8
([#87](https://github.com/pvyleta/gaggimate/issues/87)); code comments cite them as "SQ-02 D6" and so on. Where this doc
and those decisions disagree, the decisions win and this doc must be fixed.

The numbers of the design were proposed with it and accepted by the owner on 2026-12-07 (T-30): 3 failed trials before a
revert, 10 unconfirmed boots, a confirm after 60 s, 30 s before a waiting bootloader gives up, and an 8 s watchdog in the
bootloader.

### 1.3 Where the code is

| Part | Files |
|---|---|
| The bootloader | `fork/stm32/bootloader/`: `boot_start.cpp` (the first instructions), `boot_main.cpp` (reset cause, slot checks, the start of a slot), `boot_update.cpp` (the update mode), `vectors.c`, `bootloader.ld` |
| Pure logic shared by the bootloader, the slot builds and the host tests | `fork/stm32/lib/boot/src/` (library `stm32_boot`): `gm_slots_logic.h/.cpp` (layout, header, CRC, `decide()`), `gm_boot_receiver_logic.h` (the receive state machine), `gm_boot_link_logic.h/.cpp` (the bootloader's end of J1), `gm_slots_ota.h`, `gm_md5.h`, `gm_boot_outputs.h` |
| The protocol, shared with the module | `fork/lib/gm_j1/src/UartOtaSlots.h/.cpp` (`INFO`, `ACTIVATE`, the reasons, the module's plan and follow-up), on top of upstream's `UartOta.h` |
| The slot builds (application side) | `fork/stm32/lib/runtime/src/gm_slots.h/.cpp`, `fork/stm32/app/stm32_image_info.cpp`, `fork/lib/gm_j1/src/UartOtaReceiverStm32.cpp`, `GmControllerHooks::slotConfirmReady()` and `enterUpdate()` |
| The module | `fork/display/ControllerSlots.h/.cpp` (a display plugin), `fork/display/StartupModeHold.h`, `fork/display/RejectionNote.h`, `fork/lib/gm_update/src/UpdateClaim.h`; upstream's `UartOtaSender` sends |
| Builds | `fork/platformio.ini` (`stm32-bootloader`, `controller-stm32-blackpill-a` and `-b`, `display-headless-n16r8`), `fork/scripts/build/` |

## 2. Chip facts the design rests on

| Fact | Status, source |
|---|---|
| Flash timings at 32-bit parallelism (2.7 to 3.6 V), typical / maximum: one word 16 / 100 us; a 16 KB sector 250 / 500 ms; 64 KB 550 / 1,100 ms; 128 KB 1 / 2 s; a mass erase 4 / 8 s. At 16-bit parallelism a 128 KB sector takes 1.3 / 2.6 s. Endurance 10,000 erase cycles; retention 20 years at 55 C after 10,000 cycles. | VERIFIED: DS10314 Rev 8, Tables 45 and 47 |
| The internal 16 MHz clock (HSI) is within 1 % only at 25 C. From -10 to 85 C it can be 8 % slow or 4.5 % fast. That is too loose for 460800 baud next to a boiler, so the bootloader's update mode runs from the 25 MHz crystal (L-139): a divider of 3.375 gives 462,963 baud, 0.47 % fast. | VERIFIED: DS10314 Table 39; DERIVED: the divider |
| The watchdog's clock (LSI) runs at 17 to 47 kHz, 32 kHz typical. | VERIFIED: DS10314 Table 40 |
| There are 20 backup registers (80 B). A system reset or a power reset does not clear them, and they are powered from VDD or VBAT. Whether VBAT has a battery on the owner's BlackPill is not known, so nothing that must survive switching the machine off is kept there. | VERIFIED: DS10314 section 3.17; UNVERIFIED: VBAT |
| The F411's vector table has 102 entries (16 + interrupts 0 to 85, the last `SPI5_IRQn`). `VTOR` must be aligned to the number of entries rounded up to a power of two: 128 entries, 512 B. A 512 B header in front of the vector table keeps it aligned. | VERIFIED: PM0214 Rev 10 section 4.4.4, `startup_stm32f411xe.s`, `stm32f411xe.h`; DERIVED: 512 B |
| The chip's ROM bootloader cannot be reached over J1 (F1, L-164). On the STM32F411 it listens on USART1 (PA10/PA9), on USART2 only on PD6/PD5, and on USB DFU; it is bootloader version V13.0. The 48-pin F411CE has no PD5 or PD6, and J1 is USART2 on PA3/PA2, so even a jump from the application into system memory lands in a bootloader the module cannot talk to; nor can the module drive BOOT0 or NRST. USB DFU (BOOT0 held at reset) and SWD over the ST-Link stay the recovery paths, and the update through the module needs a bootloader of the fork's own. | VERIFIED: AN2606 Rev 71, section 38, Tables 84 and 85 |
| STM32duino's `IWatchdog.begin()` enables the LSI, writes the start key, then sets the prescaler and the reload value, so it takes over a watchdog that the bootloader already started. The controller calls it within milliseconds of `setup()`, through `gm_task_watchdog_start()` in `fork/stm32/app/main.cpp`. | VERIFIED: `IWatchdog.cpp`, `main.cpp`, `gm_task_watchdog.cpp` |
| The STM32 core links an image to run at an offset with two board settings. `build.flash_offset` sets both `VECT_TAB_OFFSET` and the linker's `LD_FLASH_OFFSET`. `upload.maximum_size` sets `LD_MAX_SIZE`, and the flash length is `LD_MAX_SIZE` minus the offset. The compiled core's `SystemInit()` (`system_stm32f4xx.c`) writes `VTOR = FLASH_BASE | VECT_TAB_OFFSET` whether or not `USER_VECT_TAB_ADDRESS` is defined, so a slot image's vector table is in force from reset; the slot envs define the flag anyway (section 11.2), which only the CMSIS template would need. | VERIFIED: `framework-arduinoststm32/tools/platformio/platformio-build.py`, the variant's `ldscript.ld`, `system_stm32f4xx.c` |
| The module has two app partitions of 6.25 MB each (`default_16MB.csv`). Its image, with the web UI and both controller builds inside, is about 3.4 MB (3,426,541 B on 2026-12-09), so it fits with room to spare. | VERIFIED: partition file, build sizes |

The reference manual RM0383 could not be fetched, because it is larger than the fetch tool's 10 MB limit. Three points
would come from it, and the design depends on none of them:

1. That an erase stalls only reads from flash, so code that runs from RAM keeps going. The update mode relies on this for
   keepalives only (section 7.5, step 5). DERIVED; on the bench on 2026-12-08 the link stayed up through every erase
   (BENCH, [lab notebook](../lab-notebook/README.md)).
2. Whether a system reset stops a running watchdog. The bootloader sets the watchdog up first thing either way
   (section 5.1).
3. The sector addresses. They are ST's usual F4 layout (DERIVED), written down in `gm_slots_logic.h` (`SECTOR_BASE`).

## 3. Flash layout

| Region | Sectors | Header | Vector table | Room for the image |
|---|---|---|---|---|
| Bootloader | 0 (16 KB) | none | `0x08000000` | 16,368 B; the last 16 B hold the bootloader's info words, and the link fails beyond that |
| Slot A | 1 to 5 (16 + 16 + 16 + 64 + 128 KB) | `0x08004000` | `0x08004200` | 245,248 B |
| Slot B | 6 and 7 (128 + 128 KB) | `0x08040000` | `0x08040200` | 261,632 B |

The controller image is about 160 KB (161,660 B on 2026-12-09), about two thirds of slot A, so slot A sets the size limit.
Each build is linked for one slot, and the two builds of one commit differ only in their addresses.

The bootloader's info words sit at `0x08003FF0` (`BL_INFO_ADDRESS`): the magic `"GMBL"`, the bootloader's version, the
complement of the magic, and 0. The application and, through `INFO`, the module read the version there; 0 means sector 0
holds no bootloader of ours. Version 1 had no receiver, version 2 receives updates over J1, and version 3 also refuses an
update that would erase the only confirmed image (section 7.2). Which version the owner's board runs is in
[the docs' README](../README.md#where-things-stand); a bootloader reaches a board only with an ST-Link flash.

## 4. Slot header and image info block

### 4.1 The slot header, layout 1

Each slot starts with a 512 B header, little-endian. The bootloader writes the fixed part when it installs an image. After
that, each flag word is written at most once, and nothing in the header is erased until the slot is installed again. A flag
word counts as set when it is not `0xFFFFFFFF` (erased), whatever it holds, so a write that a power cut tore still counts.

| Offset | Field | Written by, when |
|---|---|---|
| `0x000` | magic `0x31534D47` ("GMS1") | bootloader, last step of the install |
| `0x004` | layout version: 1 | bootloader, install |
| `0x008` | install sequence number: one more than the highest in either slot | bootloader, install |
| `0x00C` | image size in bytes | bootloader, install |
| `0x010` | image CRC-32, as the F411's CRC unit computes it: polynomial `0x04C11DB7`, start `0xFFFFFFFF`, 32-bit words, no reflection, no final XOR; the last word padded with `0xFF` | bootloader, install |
| `0x014` | image MD5, 16 B, as sent in `BEGIN` and checked against the received image | bootloader, install |
| `0x024` | the slot the image was linked for: 0 = A, 1 = B | bootloader, install, from the image info block |
| `0x028` | version string, 64 B, padded with NUL (stamps such as `v1.10.0-mateuino1-1-ge2871df-dirty` are 34 characters) | bootloader, install, from the image info block |
| `0x068` | CRC-32 of `0x004` to `0x067` | bootloader, install |
| `0x080` | confirmed (`"CONF"`) | application, once (section 6) |
| `0x084` | rejected, holding the reason: 1 = crashed, 2 = never confirmed | bootloader |
| `0x088` | 10 boot words, one for each start of an image that is not confirmed. Each holds the cause of the reset before that start: 1 = clean, 2 = watchdog (a failed trial), 3 = watchdog while the bootloader ran (not the image's fault) | bootloader |
| `0x0C0` | 8 activation pairs (`ACTIVATE`, D8), each a new sequence number and its complement. A pair counts only if its two words match, so a torn pair is ignored | bootloader |
| `0x100` to `0x1FF` | reserved, left erased | |

The layout is defined in code by `fork/stm32/lib/boot/src/gm_slots_logic.h`, which wins over this table.
`fork/scripts/build/gm_slot_header.py` and `fork/scripts/bench/slots_read.py` (through it) copy it in Python.
`fork/scripts/build/test_slot_layout.py`, run in CI, reads the C++ header and fails when a copy differs, and
`test/fork/test_slots_logic` checks the C++ code against the CRCs and the header that `gm_slot_header.py --selftest`
computes for a fixed image.

### 4.2 When a slot is valid

A slot is **valid** when all of these hold: the magic is there, the layout is 1, the header CRC matches, the size is not 0
and fits the slot, the slot field names this slot, the image's vector table fits (its initial stack pointer is inside the
128 KB of SRAM and its reset handler is Thumb code inside the image), and the image CRC matches. The vector table check
means the bootloader never jumps into an image that has a valid CRC but is not a program for that slot.

The bootloader checks this at every boot, with the CRC unit; a 160 KB image is about 40,000 words, a few milliseconds. The
application checks both slots the same way when it answers `INFO` (`slotValid()` in `gm_slots.cpp`).

A slot's **sequence number** is that of its last matching activation pair, or else its install number
(`effectiveSeq()`).

### 4.3 The image info block

The image info block is how the bootloader knows what it received. Every slot build carries an 80 B constant,
`gm_image_info`, aligned to 16 B and defined in `fork/stm32/app/stm32_image_info.cpp` because it carries the build's version
stamp: two magic words (`"GMII"` and its complement), the block's version (1), the slot it was linked for, the highest
header layout it writes (1), and the version string, 64 B. The bootloader and `gm_slot_header.py` find it by scanning the
image at 16 B steps for the two magic words (`findImageInfo()`). At `END` the bootloader refuses an image that has no
block, is linked for the other slot, or writes a header layout newer than the bootloader knows (section 7.5, step 6).

## 5. The bootloader at reset

### 5.1 The first instructions: outputs off and the watchdog

`Reset_Handler` (`boot_start.cpp`) runs from flash, in the `.boot` section:

1. It turns on the GPIOA and GPIOC clocks and drives PA15 (heater), PA8 (SSR2), PA1 (pump) and PC13 (valve) to their off
   level as push-pull outputs with no pull: the output latch first, so that each pin takes its off level the moment it
   becomes an output. All four switch their load on with HIGH (`GaggiuinoV3Outputs.h`). The list is in
   `gm_boot_outputs.h`, and a host test keeps it equal to `GAGGIUINO_V3_OUTPUTS`. PA15 comes out of reset as JTDI with a
   pull-up, which is why the pull is cleared. PA13 and PA14 (SWD) are never taken (a `static_assert`), so the ST-Link always
   reaches the chip.
2. It starts the watchdog and sets it to about 8 s (prescaler 256, reload 1000: 5.4 s with the fastest LSI, 15 s with the
   slowest), whether or not the reset left it running.
3. It copies the rest of the bootloader (code, constants and data) to SRAM, zeroes `.bss`, and calls `bootloader_main()` in
   SRAM through a long call.

The pins float only from reset to these first instructions, microseconds (R-07 in the
[hazard log](../safety/hazard-log.md#h-04-loads-switch-on-at-power-up-or-reset-before-the-firmware-runs)); the application
drives them off again in its own first instructions, so an image without the bootloader floats them no longer
([stm32-port.md section 4.1](stm32-port.md#41-outputs-off-from-reset)). Nothing before the copy reads SRAM: every value is an immediate or in the
`.boot` literal pool. After a change to `boot_start.cpp`, check this in the disassembly
(`arm-none-eabi-objdump -d -j .boot`): no load from `0x2000xxxx` before the copy loop.

`Fault_Handler`, also in `.boot`, takes every fault: it spins with the outputs off until the watchdog resets the chip. The
mode word then says the bootloader was running, so the reset does not count against a slot (section 5.2).

### 5.2 Reset flags and backup registers

- BKP0R to BKP16R hold T-15's post-mortem record (F4). In the slot builds a `static_assert` keeps the record within them.
- BKP17R is the mode word. The application writes "enter update" (`"UPDT"`) before it resets into the bootloader. The
  bootloader writes "in bootloader" (`"BLRN"`) while it runs and clears it just before it starts a slot. A watchdog reset
  while "in bootloader" is set is the bootloader's own and does not count against a slot.
- BKP18R holds `RCC_CSR`'s reset flags as the bootloader read them at this reset, and BKP19R holds their complement. The
  bootloader then clears the reset flags (`RMVF`), so the next reset shows only its own cause. In the slot builds the
  post-mortem (`gm_postmortem_boot()`) takes the reset cause from BKP18R when BKP19R holds its complement, then zeroes both;
  otherwise it reads `RCC_CSR`, as a build without the bootloader does.

`bootloader_main()` (`boot_main.cpp`) does this first. Then it drives PA2, J1's TX, to the UART's idle level (section
7.4), turns on the CRC unit and checks both slots (section 4.2). It runs `decide()`, writes the flag words that `decide()`
returns, 32 bits at a time, skipping a word that is already set, reads both slots' flags again (`decideAndWrite()`), and then
starts a slot or enters the update mode. So the update mode of the boot that rejects a slot reports it rejected.

### 5.3 The boot decision

`decide()` in `gm_slots_logic.cpp` takes the two slots' states, the mode word and the reset flags, and returns which slot
to start and which flag words to write. It is pure, it has host tests, and nothing else in the bootloader makes a decision.

1. If the mode word says **enter update**, wait for the module (section 7). The mode word is already "in bootloader".
2. The **candidates** are the valid slots that are not rejected, highest sequence number first, A first on a tie.
3. If the first candidate is **confirmed**, start it. If not, it is on **trial**:
   - This reset is a **failed trial** if it was a watchdog reset (`IWDGRSTF`) and the mode word does not say that the
     bootloader was running (D6). Power-on, brown-out, pin and software resets are not failures. Nor is a watchdog reset
     before the image's first start (no boot word yet), which cannot be its fault.
   - If the failures, this one included, reach **3**, write rejected (crashed) and go to the next candidate, whose start
     counts as clean.
   - Otherwise, if all 10 boot words are used, write rejected (never confirmed) and go to the next candidate.
   - Otherwise, write the next boot word with this reset's cause and start the slot.
4. With no candidate left, wait for the module, with no time limit.

### 5.4 Cases

| Case | Slot A | Slot B | Reset | Result |
|---|---|---|---|---|
| Normal | confirmed, seq 4 | confirmed, seq 3 | any | start A |
| First boot of a new image | confirmed, seq 4 | valid, seq 5, no boot words | software | boot word "clean", start B |
| Trial crashed once | confirmed, seq 4 | seq 5, 1 boot word | watchdog | boot word "failure", start B |
| Trial crashed a third time | confirmed, seq 4 | seq 5, 2 failures | watchdog | reject B (crashed), start A |
| Machine switched off during the trial | confirmed, seq 4 | seq 5, 3 boot words | power-on | boot word "clean", start B |
| Trial never confirmed | confirmed, seq 4 | seq 5, 10 boot words | any | reject B (never confirmed), start A |
| Trial confirmed | confirmed, seq 4 | confirmed, seq 5 | any | start B |
| Update requested | any | any | software, mode "enter update" | wait for the module |
| Image cut short | confirmed, seq 4 | no magic | any | start A |
| Both unusable | invalid | rejected | any | wait for the module |
| Module went back to an older release | confirmed, seq 4, activation pair 6 | confirmed, seq 5 | any | start A |

### 5.5 Starting a slot

To start a slot, `startSlot()` in `boot_main.cpp`:

1. sets the mode word back to empty, so that a watchdog reset from here on is the application's, and turns the backup
   domain's write access and the PWR clock off again;
2. sets the watchdog to its longest timeout (prescaler 256, reload 4095: 22 s with the fastest LSI, 62 s with the slowest)
   and reloads it;
3. resets the CRC unit through its RCC reset bit and turns its clock off, stops SysTick, and disables and clears every
   interrupt in the NVIC. `PRIMASK` stays clear, because STM32duino's `HAL_Delay()` needs the SysTick interrupt before the
   scheduler runs;
4. sets `VTOR` to the slot's vector table, loads the stack pointer from it and jumps to its reset handler.

On the way to a slot the chip stays on the 16 MHz HSI, as the application expects to find it, and the bootloader has started
no UART or DMA: only the update mode starts the crystal, USART2 and DMA, and it always ends in a reset (section 7.7). So the
application gets the chip as a reset leaves it, apart from the four outputs, which stay driven off, the watchdog, which
`IWatchdog.begin()` takes over (section 2), and PA2, which stays driven high until `Serial2.begin()` takes it over. The
application drives the four outputs off again in `__wrap_SystemInit()`, the first call of its `Reset_Handler`, and once
more as the first step of `setup()`.

## 6. Confirming a trial

The application confirms its own slot once, in the slot builds only (`GM_STM32_SLOTS`, D5). `gm_slots_poll()` in
`fork/stm32/lib/runtime/src/gm_slots.cpp` runs on the loop task after each pass and confirms when all of these hold:

- at least 60 s have passed since boot;
- `GmControllerHooks::slotConfirmReady()` is true (`gm_slots::confirmReady()` in `gm_slots_confirm_logic.h`, host test
  `test_slots_confirm`): J1 is connected, there is no error, a message from the module (a ping or a control message,
  `lastModulePingTime`) came within the last 5 s, the pump power is 0 and the valve is closed. A reconnect alone does
  not count, since `lastModulePingTime` is not reset when the link comes up. The module pings only
  when the protocol versions match (F2), and with a mismatch it sends no control messages either, so a trial image cannot
  confirm itself while the module and the controller disagree on the protocol (DERIVED from the code);
- the slot's own header passes its checks (`checkHeader()`) and is not yet confirmed.

Every task watchdog mark staying fresh is part of it without a check of its own: a stale mark resets the board long before
60 s, so 60 s of calls means 60 s of health.

It then programs the confirmed word: unlock, 32-bit parallelism, one word, lock, inside a critical section. That stalls the
chip once, for 16 to 100 us (section 2). Afterwards it resets the flash data cache, which may still hold the erased word.
This word is the only flash write the application ever makes (D2). It tries once per boot; a failed write is logged and
tried again at the next boot.

At its first call `gm_slots_poll()` logs the slot's state, for example
`slot A: image v0.0.0-g..., seq 1, on trial, 1 boots on trial (0 failed), bootloader v2` (`v0` means no bootloader was
found), and after the write `slot A confirmed after N s`.

## 7. The update over J1

### 7.1 Requests and answers

The update uses upstream's UART update protocol on the OTA channel (`UartOta.h`): stop-and-wait, one request and its answer
at a time, the answer `[cmd | 0x80][status][value u32]`. The fork adds two commands, which D11 allows (`UartOtaSlots.h`).

| Request | Bytes | The application (slot builds) | The bootloader |
|---|---|---|---|
| `INFO` (new) | `[0x05]` | answers from the two headers | answers from the two headers |
| `BEGIN` | `[0x01][size][md5]` | machine idle: outputs off, mode word "enter update", reset, **no answer**. Not idle: `BAD_STATE`, `BusyReason::Busy` (1) | starts or resumes the transfer into the free slot (section 7.5) |
| `DATA`, `END` | as upstream | `BAD_STATE`: no transfer runs in the application | as upstream, see section 7.5 |
| `ABORT` | `[0x04]` | `OK` | drops the transfer, answers `OK` and resets; the slot stays as the transfer left it |
| `ACTIVATE` (new) | `[0x06][slot][md5]` | as `BEGIN` | if that slot is valid, confirmed and not rejected, holds that MD5 and has an activation pair left: writes the next pair (one more than the highest sequence number), answers `OK` with that number, and resets |

For the application, **idle** means pump power 0, the valve closed, no heater setpoint above 0 and no autotune running
(`GmControllerHooks::enterUpdate()`). The module's Standby sends a heater setpoint of 0
(`Controller::getTargetTemp()` returns 0 in Standby; VERIFIED in the code). When idle, `enterUpdate()` calls
`stopOutputs()`, and `gm_slots_enter_bootloader()` masks interrupts, so that nothing switches an output on again, writes
BKP17R and resets. A malformed `BEGIN` or `ACTIVATE` gets `MALFORMED`; an unknown command gets no answer.
`controller-stm32-blackpill`, which has no bootloader, keeps the receiver that refuses every update (`UartOtaRefusal.h`,
T-07).

The bootloader refuses `ACTIVATE` with `BAD_STATE` and a reason: a transfer runs or is done (1), the slot is not valid (2),
not confirmed (3), rejected (4), holds another MD5 (5), or has no activation pair left (6). A failed write of the pair
answers `WRITE_FAILED` (7) and resets. A slot's 8 activation pairs come back only when the slot is written again.

### 7.2 The free slot

The **free slot** is where an update goes. The application's free slot is simply the slot it does not run from. The
bootloader's is the slot that `decide()` would not start after a clean reset, or A when it would start none
(`freeSlotFor()`). The two agree except when the running image is about to be rejected.

From bootloader v3 the bootloader refuses `BEGIN` with `BEGIN_FAILED`, `BeginReason::LastConfirmed` (2), while the free slot
holds the only confirmed image (`lastConfirmed()`), and then resets, so that the trial starts again. That is the case while
the newest image runs on trial: a transfer would erase the fallback before the new image had proved itself. Bootloader v2,
which the owner's board ran until 2026-12-11, does not refuse it; the module avoids sending in that case anyway (section
8.1, step 4). A `BEGIN` whose size is 0 or larger than the free slot gets `BEGIN_FAILED`, `BeginReason::Size` (1).

### 7.3 The INFO answer

The answer is 198 B (`INFO_RESPONSE_LEN`). It starts with the usual 6 B response, `[0x85][OK][layout 1 as u32]`, so a
sender that reads only 6 B is not confused. Then:

- who answers: 0 = application, 1 = bootloader;
- the running slot (`0xFF` from the bootloader) and the free slot, then a reserved byte;
- the bootloader's version, from its info words (section 3), 0 if there is none;
- for each slot, 92 B: flags (valid, confirmed, rejected), reject reason, boot words used and failures (1 B each),
  sequence number and size (u32 each), MD5 (16 B) and the whole 64 B version field. An invalid slot reports only that it is invalid.

`gm_slots_ota.h` turns a slot header into this answer, so both ends describe the slots the same way. A later layout may
only append fields (section 10).

### 7.4 The bootloader's end of the link

The update mode (`boot::runUpdate()` in `boot_update.cpp`) runs from SRAM with no interrupts: SysTick, the UART and the
DMA are polled.

- **Clock and UART.** It switches to the 25 MHz crystal and runs USART2 on PA2 and PA3 (alternate function 7, a pull-up on
  RX so an unplugged J1 reads as an idle line) at 460800 baud, 8N1: `BRR` 54, 462,963 baud. If the crystal does not start,
  it stays on the HSI: `BRR` 35, 457,143 baud, 0.8 % slow, fine at room temperature. 25 MHz needs no flash wait state.
- **Receive.** DMA1 stream 5, channel 4, fills a 4 KB circular ring (89 ms of a full wire), so no byte is lost while the CPU
  waits on the flash.
- **Frames.** `gm_boot_link_logic.h` speaks just enough of `UartTransport`: the same frames (COBS, CRC-16, a channel byte)
  and the same keepalive handshake, every 250 ms while the link is up and every 50 ms while it does not hear the module
  (F3). It drops frames on every channel except the OTA channel.
- **Listening first.** It listens for 300 ms before its first keepalive. Right after the application's reset the module is
  still sending keepalives every 250 ms; hearing one first makes the bootloader's first keepalive say that it hears the
  module, so the module does not drop the link and stop the machine's session in the middle of an update.
- **PA2 driven high.** `boot_main.cpp` drives PA2, J1's TX, to the UART's idle level on every path, before the slot checks,
  where it would otherwise float from reset until the application opens USART2 about 5 s later. With that line floating,
  the module saw its link go down and up every 1 to 2 s while the bootloader waited, most likely from its own keepalives
  coupled in through the next wire (DERIVED; the [lab notebook](../lab-notebook/README.md) has the reasoning and the bench).

### 7.5 Timing of a transfer

The module sends with upstream's `UartOtaSender`: 1.5 s for each answer, 10 s for `END`, and 8 retries. The
timing was settled in SQ-02 section 8.4, item 3.

1. The application does not answer `BEGIN` or `ACTIVATE`. It resets into the bootloader, which is listening within
   milliseconds. The sender sends the request again after 1.5 s, and the bootloader answers at once: nothing is erased at
   `BEGIN`.
2. A `BEGIN` with the same size and MD5 as the transfer under way is a duplicate, not a restart. It is answered OK with the
   offset reached, and nothing is lost. The next `DATA` then arrives at the wrong offset and gets `BAD_OFFSET` with the
   expected offset, from which the sender carries on. The same rule resumes a transfer after the module restarts. A
   `BEGIN` with another size or MD5 starts again from offset 0.
3. Each sector is erased when the first `DATA` that reaches it arrives, before that chunk is written. The slot's first
   sector holds the header and is erased first, so the slot is invalid from the first erase on. The longest wait for one
   answer is one 128 KB erase, up to 2 s, which is longer than the sender's 1.5 s. A request that arrives while the flash is
   busy is dropped, and the bootloader answers the first copy when the erase ends; the sender takes that as the answer to
   its retransmit. Answering the repeat as well would send a second answer, which upstream's sender would take for the next
   chunk's. A repeat of the last chunk that arrives after its answer was lost is acknowledged again, as upstream does.
4. The first `DATA` (offset 0, the vector table) is checked before anything is erased: the initial stack pointer must be
   inside SRAM and the reset handler inside the free slot. A build for the other slot is refused there with
   `WRITE_FAILED`, `WriteReason::NotForSlot`. A chunk that is not a whole number of words and not the last one is refused with
   `WriteReason::Alignment`, and nothing is ever written outside the free slot.
5. The bootloader runs from SRAM, so during an erase it still receives and sends keepalives (DERIVED, section 2), and the
   module's 1 s link timeout does not run out: the wait for the flash polls the link. Only the start-up code, the fault
   handler and the vector table stay in flash; the bootloader enables no interrupt. If keepalives did stop, step 3 would
   still carry the transfer, and the module would only log a link drop.
6. At `END` the bootloader reads the image back from flash for the MD5 (about a tenth of a second for 160 KB at 25 MHz,
   DERIVED, well inside the sender's 10 s), finds the image info block, checks the vector table again, computes the CRC-32,
   writes the header's fixed part and then the magic, answers OK and resets 100 ms later. The new image then starts on
   trial. If a check fails, it answers `VERIFY_FAILED` with a reason (MD5 1, no image info 2, wrong slot 3, newer layout 4,
   vector table 5, header write 6), leaves the slot invalid, and resets 100 ms later, and `decide()` starts the newest valid
   slot.

A transfer of 160 KB takes about 160 chunks of 22 ms on the wire, plus the answers and 2 to 5 s of erases: about 10 s in
all (DERIVED; F6 estimated 10 to 20 s).

### 7.6 Outputs and watchdog during an update

- The bootloader never switches an output on: they stay driven off from its first instructions (section 5.1). The heater
  stays off for the whole update, so the boiler temperature cut-offs have nothing to watch. The application's cut-offs,
  link-loss stop, fail-safe and task watchdog do not change.
- The application enters the bootloader only through `BEGIN` or `ACTIVATE`, only when idle, and only after
  `stopOutputs()`.
- The bootloader's watchdog runs at about 8 s (section 5.1) for the whole update mode, and every pass of its loop reloads
  it, including the passes while it waits for an erase. That is longer than any single erase (2 s), so even a stalled CPU
  cannot trip it.

### 7.7 Leaving the update mode

The update mode always ends in a reset, never in a jump, so the next boot's `decide()` runs on what is in flash:

- 100 ms after an install, an activation, an `ABORT`, a failed check at `END`, a failed activation write, or a `BEGIN`
  refused because the free slot holds the only confirmed image, so that the answer leaves first;
- 30 s after the last update request, if a slot could start. Every request on the OTA channel restarts this give-up,
  `INFO` included; keepalives do not. A module that stays connected but sends no request, for example after it gave up on
  an error, would otherwise keep the machine stopped in the bootloader until a power cycle.

With no slot that can start, the bootloader waits for good, outputs off.

## 8. What the module does at start

`ControllerSlots` (`fork/display/ControllerSlots.cpp`, built with `GM_CONTROLLER_SLOTS` in `display-headless-n16r8`) is a
display plugin that `Controller::setup()` registers. Its check runs once after each module start, in a task of its own, so
the web UI stays up. A module built without the controller images (section 11.3) logs that it does not update the
controller, and does nothing else.

The task waits until J1 is up and then takes the OTA channel over; upstream's sender is not used in this build
(`GM_OTA_NO_CONTROLLER_UPDATE`). It sends through a `UartOtaSender` of its own: `request()` for `INFO` (3 tries),
`ACTIVATE` and `ABORT`, and `transfer()`, the requests of `run()`, for the image (section 7.5).
Each install step runs between `ota:update:start` and `ota:update:end`, as upstream's update does, so the module shows
"updating" and starts no process meanwhile. While the module installs an image of its own (an install by tag), the check
waits, and plans again after it (`UpdateClaim`).

### 8.1 The check

The application acts only with the machine idle (D1). At start the machine is in Standby, because the startup mode waits for
the check (section 8.3), so the update goes ahead at once.

1. Send `INFO`. If nothing answers, the controller has no slot support (the refusal receiver ignores unknown commands): log
   it and stop.
2. If the slot that runs, or that the waiting bootloader would start, holds the module's build for that slot (same MD5), and
   it is not rejected, the controller is up to date: stop.
3. Take the free slot from `INFO`, and the module's build for that slot. If the free slot already holds that MD5:
   - and it is rejected, log the reason and stop. The module never sends a rejected image again on its own (D7);
   - otherwise it is an earlier confirmed image, for example after the module went back to an older release: send
     `ACTIVATE` (D8). If the bootloader refuses it because the slot's 8 activation pairs are used up, send the build into
     that slot instead, once, unless the other slot runs a trial (section 8.5).
4. If the free slot holds another build, the only confirmed one, and the current build runs on trial, send `ACTIVATE` for
   the free slot first, wait for its application and plan again: the trial's slot is then the free one, and the confirmed
   build is never erased (T-58). This matters with bootloader v2, which would let the transfer erase it; v3 also refuses such
   a `BEGIN` (section 7.2). At most one such switch back is made per start. If the switch back fails other than as busy (the
   bootloader refuses it, for example because the slot has no activation left; no answer to `ACTIVATE`; another slot runs
   after the switch; or no application answers within 5 minutes), send nothing and follow up the trial's slot as in step 6,
   so that a bootloader left waiting gets its `ABORT` (T-79). A refused `ACTIVATE` leaves the bootloader waiting (its
   receiver does not leave on that refusal), so without the follow-up the machine would stand stopped for the bootloader's
   30 s at every start until the trial confirmed itself or used its boots.
5. Otherwise send that build: `BEGIN`, the chunks, `END`. A `DATA` refused other than with `BAD_OFFSET`, or a controller
   that stops answering, ends the transfer with `ABORT`.
6. After a transfer or an activation, also one that failed, follow up the slot it wrote (section 8.4): `INFO` every second
   until an application answers, which ends the check and lets the startup mode go, then every 10 s, for up to 5 minutes
   in all, and log whether the new slot was confirmed or rejected.

`planUpdate()` in `UartOtaSlots.h` makes the choice of steps 2 to 5 (`UpToDate`, `Rejected`, `Activate`, `Revert`,
`Send`). Before an install step the module waits for Standby, checking every 2 s, unless the bootloader already answered
`INFO`: nothing runs then, so it sends at once. That is also what happens when the module restarts in the middle of an
update, or when no slot is valid: the waiting bootloader lets the module send at once. With a protocol mismatch the module
counts the machine as idle, since it then drives nothing (`Controller::updateControl()` returns early).

### 8.2 A busy controller

If the machine is not idle when the check wants to send (the owner pressed Brew during the check, or the check took over
60 s), the module waits for Standby. If the application refuses `BEGIN` or `ACTIVATE` as busy anyway, the module plans and
tries again 5, 10, 20, 30, 30 and 30 s after each refusal (`gm_uart_ota::busyRetryDelayMs()`), about two minutes in all, and
then gives up until its next start.

This covers the case where the module cannot see the machine: with a protocol mismatch it sends the controller nothing, so
a controller left heating by an earlier module refuses until its link-loss stop makes it idle. That stop trips once
`(now - lastPingTime) / 1000 > 20` in whole seconds (`PING_TIMEOUT_SECONDS`), so 21 to 21.25 s after the last ping or
after the link came up, up to 23 s on the HSI fallback's slow clock. It calls `stopOutputs()`, whose `Heater::stop()` sets
the setpoint to 0, so the controller is idle from then on. The schedule covers the stop by four tries. Each try goes
through the plan again, so it waits for Standby wherever the module can see the machine and never reaches a process that
runs. Before each try the module waits for J1 to be up, since the link-loss stop mutes the
link for 2 s. The check's phase goes back to "checking", so a held startup mode waits only up to its 60 s limit.

Only the application answers `BusyReason::Busy`. The bootloader's `ActivateReason::TransferRunning` to `ACTIVATE` has the same value, so
`gm_uart_ota::refusalOf()` counts a refusal as busy only when the `INFO` before it came from the application. A bootloader
reached through the application's reset has no transfer to refuse for.

### 8.3 The startup mode waits for the check

Upstream's `Controller::onSystemInfo()` applies the startup mode the first time the application answers, about half a
second before `ControllerSlots` asks `INFO`; with a startup mode of Brew the update would then wait for Standby, which means
the standby timeout. So `Controller::onSystemInfo()` and
`AutoWakeupPlugin::checkAutoWakeup()` (upstream's files) switch through `Controller::setAutomaticMode()`. It raises
`controller:mode:automatic`, which the plugin takes over while its check runs (`ControllerSlots::holdMode()`). While the check runs, a mode other than Standby is held (`StartupModeHold.h`), and the
machine stays in the Standby that `Controller::setup()` starts in: `updateControl()` sends heater setpoint 0, pump power 0
and the valves closed, which is what `enterUpdate()` takes as idle. Standby itself is never held: a startup mode of
Standby is applied at once.

`ControllerSlots::loop()`, called with the other plugins' from the Arduino loop, switches to the held mode when:

- the check decides or ends: up to date, rejected (D7), no answer to `INFO`, any other end of the check, or the first
  `INFO` answer from an application in the follow-up (section 8.4) after `ACTIVATE` or a transfer. That is the new build
  after its restart, or the old one after a refused `ACTIVATE` or a failed switch back. After a switch back that worked
  (section 8.1, step 4), the application's answers that `revert()` waits for do not end the hold (it does not call
  `decided()`): the check plans again, and the hold lasts through the transfer that follows until the follow-up's first
  answer from an application, or until the check ends otherwise. The machine stays in Standby meanwhile, as during any
  install (DERIVED from `ControllerSlots.cpp`). The hold does not wait for the 60 s confirm;
- or 60 s have passed since the first hold (`StartupModeHold::LIMIT_MS`) and the check has not sent `ACTIVATE` or
  `BEGIN` yet, so that a stuck check never keeps the machine cold. The check then waits for Standby. Once the install
  has started, the limit no longer releases the mode: from `ACTIVATE` or `BEGIN` until an application answers, the mode
  stays held, so it is never applied to whichever build answers first. The install ends on its own: a switch back
  (section 8.1) waits up to 5 minutes for an application, the transfer gives up after its retries, and the follow-up
  stops 5 minutes after it. So a controller that never comes back keeps the machine in Standby for about 10 minutes plus
  the transfer (DERIVED from `ControllerSlots.cpp`).

The held mode is dropped, and the machine stays in Standby, when something else decides first:

- any other change of mode (`controller:mode:change`): the owner pressing Brew, Steam or Standby, a plugin, the standby
  timeout. The owner's choice wins, and the update waits for Standby. The exception is the Standby that the module's
  disconnect path sets after a link loss during the install (`StartupModeHold::linkLost()`): it keeps the held mode;
- a link loss that the update did not cause (`controller:bluetooth:disconnect` outside the install phase), a controller
  error and an autotune start. Each of them would leave the machine in Standby after the startup mode had been applied.
  From `ACTIVATE` or `BEGIN` until an application answers, the link drops on the controller's resets, and those drops keep
  the held mode.

If one of these, or the owner's Standby, comes between `loop()` taking the held mode and the switch to it, `loop()` sees it
in `StartupModeHold::cancels()` and goes back to Standby. One narrow race is known (T-58): if the 60 s limit runs out in the
instant the check starts the install, `loop()` can still apply the held mode once; the controller's idle gate then refuses a
`BEGIN` that arrives after the mode's commands. In that race a link loss right after the install starts does not bring the
machine back to Standby either, since during the install the Standby that follows a link loss keeps the held mode and does
not count as a cancel.

The boiler fill at start (`BoilerFillPlugin`, on `controller:ready`) still starts its pump process at once; the check
waits until it ends, a few seconds, since the pump is not idle.

### 8.4 The follow-up and a waiting bootloader

The bootloader restarts its 30 s give-up at every request, `INFO` included (section 7.7), and it changes only over the
ST-Link (section 10), so the module must not hold a waiting bootloader in update mode by asking. A bootloader waits after a
failed step: a refused `ACTIVATE` (for example with no activation left), a `BEGIN` with no answer or refused for its size,
or a transfer cut short. `gm_uart_ota::followUpStep()` decides for each `INFO` answer in the follow-up:

- from an application: ask again, at the follow-up's pace;
- from the bootloader, the first time, while a slot is valid and not rejected: `ABORT`. The bootloader answers OK and resets
  100 ms later, and the next boot's `decide()` starts the newest valid slot, the one the give-up would have started;
- from the bootloader otherwise (no slot to start, or still waiting after the `ABORT`): no `INFO` for 40 s at a time
  (`BOOTLOADER_PAUSE_MS`). That is longer than the give-up, with room for the HSI fallback's 8 % (section 2), so the give-up
  runs if it can.

`ABORT` ends the stop within about a second instead of 30 s and needs no assumption about the bootloader's give-up time.
It erases and writes nothing, and after an install or an activation it changes nothing; bootloader v2 handles it the same
way. A bootloader with nothing to start gets no `ABORT`: it would only reset into the same wait. The check at start does not
use this step: there a waiting bootloader, also one with no valid slot, is what lets the module send at once.

The follow-up watches the slot the step wrote or activated; after a switch back that did not end with the confirmed build
running, it watches the trial's slot (`gm_uart_ota::followUpSlot()`), so that its `ABORT` starts the trial again at once and
it sees the trial confirm itself, which lets the next start send.

### 8.5 A slot with no activation left

Each switch back to a build still in the other slot writes one of that slot's 8 activation pairs, which come back only when
the slot is written again. When the bootloader refuses `ACTIVATE` with `ActivateReason::NoActivationLeft`, it keeps waiting (the
receiver does not leave on that refusal), and the module sends the build into the same slot at once: the transfer erases and
rewrites the slot's header, which frees all 8 pairs, and the new copy starts on trial, as any install. Not when the other
slot runs a trial: then the spent slot holds the only confirmed build, which bootloader v3 refuses to erase and v2 would
erase (`gm_uart_ota::activateStep()`).

The module keeps the spent slot in its preferences (namespace `ctrlslots`: the slot, its sequence number and its MD5 as
`INFO` reported them, and whether the transfer failed; `SpentSlot`). While `INFO` shows that slot unchanged, a later start
does not send the `ACTIVATE` that would be refused: it sends the build if the other slot holds a confirmed build, does
nothing while the other slot runs a trial (once the trial has confirmed itself, a later start sends), and does nothing at all
once that transfer failed with the slot left as it was, until the module carries another controller build. "Unchanged"
means the same slot, valid, with the same sequence number and MD5: a slot's sequence number in `INFO` is `effectiveSeq()`,
which no activation can change once all pairs are used, and which an install raises. The record is forgotten when the slot
is written (an install gives it a new, higher sequence number; no activation can change a spent
slot's) or when the module carries another build for it. A transfer that fails after its first chunk has erased the slot,
so the next start plans an ordinary transfer, which is retried at each start.

A slot whose switch back (section 8.1, step 4) was refused is not kept as a `SpentSlot`: that record holds only the module's
own build for the slot, and this slot holds another one. Each later start costs the idle controller a restart of a few
seconds instead, until the trial confirms itself or has used its boots.

### 8.6 What the module logs

Each step goes to the serial log (tag `ControllerSlots`) and, with `GM_REMOTE_LOG`, into the controller log at
`/api/controller/log` as `[module] controller update: ...`: what `INFO` showed, the plan, each refusal with its reason,
the progress of a transfer, every hold, release and drop of the startup mode, and the follow-up's result (`slot B runs
..., confirmed`, or rejected with its reason). For a rejected image the note gives its boots and, apart from them, what
failed (`gm::rejectionText()` in `fork/display/RejectionNote.h`):

- rejected after crashing: `rejected for crashing: 3 boots, 3 ended in a watchdog reset`. The count is
  `gm_uart_ota::failedTrials()`: the boot words' failures plus the crash that rejected it, which the bootloader writes
  as the rejected word and not as a boot word;
- never confirmed: `rejected, not confirmed in 10 boots`. That implies no failure: ten starts that each ended before the
  60 s confirm (section 6), for example with the machine switched off and on, or with no module pinging, reject an image
  as well. If boot words recorded watchdog resets, the note adds them: `(1 watchdog reset before the last)`. How the
  last run ended is recorded nowhere: a watchdog reset there that was not the third failure leaves no boot word (DERIVED
  from `decide()`);
- any other value of the rejected word: `rejected (reason N): ...` with the boots and the boot words' failures.

## 9. Failure cases

| Case | What happens | How it ends |
|---|---|---|
| Transfer cut: J1 unplugged, or the module stops | the bootloader waits, outputs off | 30 s after the last request it starts the newest valid slot. The half-written slot has no magic. The module sends again at its next start |
| Module reset mid-transfer | the module is back within seconds and sends `INFO`, then the same `BEGIN` | the duplicate `BEGIN` resumes the transfer (section 7.5, step 2) |
| Power cut during an erase | the sector may be half erased | the slot fails its magic, header CRC or image CRC. The other slot starts at power-on, and the module sends again at its next start |
| Power cut while writing the image or the header | no magic yet, or a torn magic | as above |
| Power cut while confirming | a torn confirmed word | counts as confirmed: the image had run 60 s in good health |
| Power cut while writing a boot word, the rejected word or an activation pair | a torn word | a torn boot word counts as a boot, not a failure. A torn rejected word counts as rejected. A torn activation pair is ignored, and the old order stays |
| Bad image: MD5, image info, wrong slot, newer header layout, vector table | refused at the first `DATA` or at `END` | the slot stays invalid and the newest valid slot starts. The module logs it and tries at its next start |
| Crash during a trial: fail-safe stop, fault or task stall | watchdog reset, one failure counted | at the third failure the slot is rejected and the other slot starts. The module logs it and does not send it again (D7) |
| Machine switched off during a trial | power-on reset, not a failure | the trial goes on. After 10 unconfirmed boots the slot is rejected |
| Rejected image | it stays in its slot with its MD5 and reason | the module skips it while it carries that MD5. A module release with a different controller build, or the ST-Link, moves on |
| Module back to an older release | the other slot may hold its build, confirmed | `ACTIVATE`, with no transfer. Otherwise a normal transfer. After 8 such switches the slot has no activation left: the module sends the build into it instead, which renews them (section 8.5) |
| Update while a trial runs | the free slot holds the only confirmed build | the module switches back to it with `ACTIVATE` and then sends into the trial's slot, so a confirmed build always stays. Two slots cannot keep three images, and the unproven one goes. Bootloader v3 also refuses such a `BEGIN` |
| The application is busy | `BEGIN` or `ACTIVATE` refused with `BusyReason::Busy` | the module tries again for about two minutes (section 8.2), then at its next start |
| A bug hangs the bootloader | its watchdog resets it, not counted against a slot | if it repeats, only the ST-Link brings the board back. The bootloader is the one part the link cannot fix |
| No valid slot | the bootloader waits for good, outputs off | the module's start check sends the slot A build |

## 10. The frozen path

None of these may change between releases, or an older controller or bootloader can no longer be brought up to date (D11):

- the J1 framing (COBS, CRC-16, 460800 baud) and the keepalive format;
- the OTA channel number (1);
- the command codes and request layouts of `BEGIN`, `DATA`, `END`, `ABORT`, `INFO` and `ACTIVATE`, the 6 B response, and
  the reason values;
- the `INFO` layout. New fields may only be appended, under a new layout number;
- the version field of the controller's system info;
- the slot addresses, slot header layout 1 and the image info block;
- the meaning of BKP17R to BKP19R.

The bootloader is updated only over the ST-Link, so everything it reads is frozen by definition. `gm_slots_logic.h`,
`gm_boot_link_logic.h` and `UartOtaSlots.h` say so at the values concerned, and a new header layout needs a new `LAYOUT`
value, never an edit of this one.

Upstream has changed this wire format once. Its J1 transport, `lib/NanoPbComm/src/uart/`, has four commits up to
`f2cf708` (2026-12-07); only `2dbdf44` (2026-11-12, released in `v1.10.0`) changed bytes on the wire: it added a channel
byte to every frame and a flag byte as the keepalive, and added the UART update, so an end at `v1.9.0` cannot talk to one at
`v1.10.0`. `SystemInfo.version` has been field 2 since `ccfe792` (2026-05-30). VERIFIED from upstream's git history.

**The guard (T-33).** The fork's own suites (`test_boot_link`, `test_boot_receiver`, `test_uart_ota_slots`) test the
bootloader's copy of the rules and never compile upstream's transport, so a change on upstream's side would leave them
passing. `test/fork/test_frozen_link` therefore compiles upstream's `UartTransport.cpp` and compares what it sends and
accepts with recorded bytes: the framing, both keepalives and their timing, the OTA channel, the six requests, the answers,
the chunk and status values, the baud rate constant, a new command in upstream's list, and the version field in
`gaggimate.proto` and `.options`. The recorded frames were computed by a separate implementation of COBS and CRC-16, not by
the code under test. When it was written it failed on each of 17 deliberate changes: the channel number, the keepalive
flag, interval and length, the link timeout, the largest datagram, the CRC's start value and byte order, the baud constant,
the COBS run length, a renumbered or a new command, the byte order of numbers, the chunk size, a renumbered status, and the
version field's number and size. Run it after every upstream merge
([upstream-merge.md](../runbooks/upstream-merge.md)). A failure is not a reason to update the bytes: either keep the old
form in the fork, or flash the bootloader and a slot over the ST-Link together with the module's new firmware, and record
the new bytes in that same commit. It does not check how
`GaggiMateClient` opens the port (8N1), or the slot layout and the backup registers, which are the fork's own and which no
merge touches.

## 11. Builds, files and tests

The stock envs (`controller`, `display`, `display-headless-8m`) see none of this.

### 11.1 The bootloader: `env:stm32-bootloader`

- No framework: the platform's bare builder and CMSIS registers only; C++ without exceptions or RTTI (the bare builder's
  flags), with no heap and no static constructors (the linker script refuses one). The sources are a library of their
  own (`fork/stm32/bootloader/library.json`) next to the `stm32_boot` library, so the env builds nothing from `src/`.
  `-I lib/NanoPbComm/src` gives it the pure J1 headers (`uart/UartFraming.h`, `uart/UartOta.h`), and `lib_deps`'
  `gm_j1` (`fork/lib/gm_j1`) the fork's requests; the NanoPbComm library itself is not built there.
- `fork/scripts/build/stm32_bootloader_build.py` adds the CMSIS and device include folders of two packages the controller
  env already installs (build `controller-stm32-blackpill` once first), the C++-only flags (`-fno-threadsafe-statics`,
  `-fno-use-cxa-atexit`) and `-nostartfiles`. `-fno-tree-loop-distribute-patterns` keeps GCC from turning the start-up
  code's copy loops into `memcpy` calls, which would live in SRAM before the copy.
- `bootloader.ld` puts the vector table (`vectors.c`, the 16 system vectors only) and `.boot` in flash and everything else
  in SRAM, loaded from flash. It fails the link if the code grows into the info words at `0x08003FF0`, if there is a static
  constructor, if the info words are missing, or if less than 4 KB of SRAM is left for the stack.
  `board_upload.maximum_size = 16384` and `board_upload.offset_address = 0x08000000`, so an upload writes sector 0 only.
- The bootloader uses about 8 KB of sector 0 (v3: 7,948 B and the 16 B of info words). PlatformIO's own size line says 0 B, because the sections have
  their own names; read the linker's `Memory region` lines instead (`--print-memory-usage`).

### 11.2 The slot builds: `env:controller-stm32-blackpill-a` and `-b`

- Each `extends = env:controller-stm32-blackpill`. Slot A sets `board_build.flash_offset = 0x4200` and
  `board_upload.maximum_size = 262144` (`0x40000`); slot B sets `0x40200` and `524288` (`0x80000`). Both add
  `-DGM_STM32_SLOTS`, `-DGM_STM32_SLOT=0` or `1`, and `-DUSER_VECT_TAB_ADDRESS`, so that `SystemInit()` sets `VTOR` to the
  slot's vector table itself (section 2); the bootloader sets it before the jump as well.
- The post-build step `fork/scripts/build/stm32_slot_image.py` writes `firmware.bin`, the image the module sends, and
  `slot.bin`: the header (confirmed, sequence 1) and the image, for the ST-Link, through `gm_slot_header.py`, which makes
  the bootloader's checks first. With `GM_SLOT_TRIAL=1` in the environment it leaves `slot.bin` on trial instead, to watch
  the image confirm itself after 60 s or be rejected.
- Uploading a slot env replaces the upload's `program` command: write `slot.bin` at the slot's address, verify it, erase the
  other slot's first sector (6 for A, 1 for B) and reset, so the flashed image is the only valid one. It refuses any upload
  protocol but the ST-Link, because another one would write the image over the bootloader.
- `env:controller-stm32-blackpill` stays as it is, linked at `0x08000000`, with the receiver that refuses every update.
  Flashing it over the ST-Link overwrites the bootloader and returns the board to the layout without slots. That is the way
  back from this whole feature.

### 11.3 The module carries the slot builds

- `fork/scripts/build/build_controller_images.sh` builds `-a` and `-b` in one run and copies their `firmware.bin` to
  `src/display/controllerimages/controller-a.bin` and `controller-b.bin` (git-ignored). It then writes
  `controller_images.h` (sizes, MD5s, version) and `controller_images_blob.S` with
  `fork/scripts/build/embed_controller_images.py --write`, so both exist before the module's first build. It refuses to run
  with `PLATFORMIO_BUILD_FLAGS` set, so that a test-fault build cannot ride along into the module.
- `env:display-headless-n16r8` sets `-DGM_CONTROLLER_SLOTS` and keeps `GM_OTA_NO_CONTROLLER_UPDATE`, so upstream's download
  path for the controller stays off; no web UI change is needed (D1). Its pre-build hook
  `fork/scripts/build/embed_controller_images_pre.py`, listed after the version stamp, checks the pair with
  `gm_slot_header.py`'s checks and writes the two files again. `controller_images_blob.S` links both images into
  `.rodata.embedded` with `.incbin`, as `web_ui_blob.S` does for the web UI, and the module sends them straight from its
  flash.
- Images whose version is not the module's own stop the build (D10). With no images the hook writes a stub and warns, and
  that module never updates the controller.

### 11.4 Releases

`fork/scripts/release/release_fork.sh --build` runs `build_controller_images.sh` before it builds the bootloader, the
module and the wide display, and its checks refuse a display image that does not hold both slot builds of the tag byte
for byte. A release ships both boards' images, which carry the controller, plus the bootloader and the slot A image
(header and image) for the ST-Link, for recovery only. The details are in
[releasing.md](../runbooks/releasing.md) section 8.1.

### 11.5 Flashing over the ST-Link

With the ST-Link connected and the machine unplugged at the wall:

```
python -m platformio run -e stm32-bootloader -t upload
python -m platformio run -e controller-stm32-blackpill-a -t upload
```

The first command writes sector 0 only. Until the second one runs, the bootloader finds no valid slot and waits with the
outputs off. The way back is `python -m platformio run -e controller-stm32-blackpill -t upload`, which overwrites the
bootloader. After that, a new controller reaches the board through the module; the ST-Link is for the bootloader and for
recovery.

### 11.6 Host tests

In `pio test -e native`:

- `test_slots_logic`: the layout, the header CRC and checks, the image info block, `decide()` against the cases of
  section 5.4 and every torn-word case, the output pin list against `GAGGIUINO_V3_OUTPUTS`, and the Python header writer
  against the C++ reader on one fixed image.
- `test_boot_link`: the bootloader's end of J1, frames and keepalives.
- `test_boot_receiver`: the bootloader's receive state machine on a byte array: duplicate `BEGIN`, resume, erase points,
  repeated chunk, the refusal at offset 0, the checks at `END`, `ACTIVATE`, MD5 against the RFC's test vectors; and the
  `INFO` in the boot that rejected a slot; and the
  module's steps against the real receiver: after a refused `ACTIVATE` the `ABORT` ends the wait with nothing erased and
  the old slot starts; after a cut transfer the old slot starts; an `ABORT` after an install leaves the new slot in place;
  a bootloader with no valid slot gets none; the transfer into a spent slot frees all 8 pairs; with the other slot on trial
  the module sends nothing and the receiver would refuse the `BEGIN`; after a refused switch back the follow-up's `ABORT`
  erases nothing and the reset starts the trial, the slot the follow-up watches.
- `test_uart_ota_slots`: `INFO` encoding and decoding, `appAction()`, `planUpdate()`, the module's switch back (`Revert`)
  against the bootloader's refusal of a `BEGIN` over every combination of valid, confirmed and rejected slots and their
  order, the follow-up's step against the bootloader's own `decide()` for every slot state, the busy refusal's
  classification and retry schedule, the spent-slot record and `activateStep()` against `gm_slots::lastConfirmed()`,
  `followUpSlot()`, and `failedTrials()` and the rejection note's text (`RejectionNote.h`) through the bootloader's own
  `decide()` (3 failures after a crash loop; 10 boots, not confirmed, with and without a watchdog reset among them).
- `test_startup_mode_hold`: `StartupModeHold`.
- `test_slots_confirm`: when a trial image may confirm itself (section 6): each condition alone, a message 5000 ms old
  counting and 5001 ms not, no message since boot, and one newer than the clock's reading.
- `test_frozen_link`: the guard of section 10.

### 11.7 BlackPill sim tests

`fork/scripts/sim.sh stm32 test` runs the real bootloader and slot A image in Renode (`fork/sim-stm32/`), with `j1.py` in
the module's place where a test needs it:

- `boot.robot`: the real images boot through the bootloader;
- `flash.robot`: the bootloader installs an image over J1 into a slot full of junk, and injected flash faults (a word left
  unerased, an error flag) reach it;
- `dma.robot`: `j1.py` frames as the module does, checked against the bytes `test_frozen_link` records, and the update mode
  receives through its DMA ring three times over;
- `clocks.robot`: the update mode counts its 30 s at 25 MHz;
- `reset_flags.robot`: the reset flags reach the application through BKP18R, and a watchdog reset counts as a failed trial;
- `followup.robot` and `followup_info.robot`: `INFO` every second keeps a waiting bootloader in update mode, `ABORT` ends it
  at once, a single `INFO` lets it leave 30 s later, and with no slot to start an `ABORT` only resets into the same wait;
- `refusals.robot`: the real controller refuses `BEGIN` as busy while it heats with no pings and takes a try after its
  link-loss stop; the real bootloader still waits after a `ActivateReason::NoActivationLeft` refusal and takes a `BEGIN` at once.
  The sim has only the slot A image, so the transfer into a spent slot is checked only by the host tests.

The module's own code is not in the BlackPill sim; the host tests cover it.

### 11.8 Bench tools

In `fork/scripts/bench/`: `outputs_poll.tcl` reads the four outputs over SWD while the board runs, `slots_read.py` reads
the slot headers and the backup registers over SWD without halting the core, and `reset_during_erase.tcl` resets the chip
over SWD in the middle of an erase, a stand-in for a power cut there (the reset cause is then "software"). A test-fault
build (`env:controller-stm32-blackpill-faulttest-a`) faults 20 s after boot, but only in a boot that found no post-mortem
record, so a trial crashes once and then confirms itself; add `-DGM_STM32_TEST_FAULT_EVERY_BOOT` to fault at every boot, so that a slot on
trial fails three times and is rejected ([faults-and-watchdog.md](faults-and-watchdog.md)).

## 12. Open questions

- **Not run on the board.** The bench of 2026-12-08 (T-32, [lab notebook](../lab-notebook/README.md)) did not stage, so
  these are covered by host tests or the BlackPill sim only: a power cut during the confirm word, a boot word, the rejected
  word or an activation pair (microsecond windows); a bad image refused at the first `DATA` or at `END`; an update while a
  trial runs (the module's switch back, and bootloader v3's refusal); a bootloader that hangs; J1 pulled mid-transfer (a
  module held in reset stood in); a real power cut during an erase (an SWD reset stood in, with a software reset cause);
  several power cuts within one trial. Since that bench, the follow-up's `ABORT` and pause (T-37), the busy retries and the
  transfer into a spent slot (T-76), and the follow-up after a refused switch back (T-79) have not run on the machine
  either.
- **A follow-up note that did not appear.** On that bench, after the module was held in reset for 5 s mid-transfer, the
  trial confirmed (log and header) but the module did not log `slot B runs ..., confirmed`. The same situation logged it
  correctly in another case. Not reproduced.
- **Seen on the board with bootloader v3** (BENCH, mains unplugged, 2026-12-11,
  [#219](https://github.com/pvyleta/gaggimate/issues/219)): it starts the slots v2 wrote, takes an update from the
  module, and answers `INFO` with the rejection written in that boot. Its refusal of a `BEGIN` that would erase the only
  confirmed slot is still host-tested only, since the module never sends one.
- **From RM0383**, not read: whether a system reset stops a running watchdog (section 2). And whether the owner's BlackPill
  has a battery on VBAT is not known.
