# Updating the BlackPill through the module

## 13. Updating the BlackPill through the module (SQ-02 design, stage 0)

Design written 2026-12-07 for SQ-02 stage 0. Stage 1 (T-30) built the bootloader and the slot builds the same day; 13.15
records what was built and where it differs, and the bench that ran it on the board the same day. Stage 2 (T-31, 2026-12-08)
built the receiver and the module's side, not yet run; 13.16 records it. The owner's decisions D1 to D11
and the findings F1 to F6 are in [SQ-02 section 8](https://github.com/pvyleta/gaggimate/issues/87). This section turns
them into a design that stages 1 to 3 can build and test. Where the two disagree, D1 to D11 win and this section must be fixed.

**In plain words.** A small program of our own, the bootloader, takes the first 16 KB of the BlackPill's flash. It is only ever
written over the ST-Link. The rest of the flash holds two copies of the controller firmware, slot A and slot B. At every reset
the bootloader first switches the heater, SSR2, pump and valve off, then picks a slot and starts it. When the module starts and
sees that the controller runs a different build from the one the module carries, it asks the controller to reset into the
bootloader. It then sends its build over J1 into the slot that is not running, and the bootloader starts the new build on trial.
After a minute of healthy running with the module, the new build confirms itself. If it keeps crashing, or never confirms, the
bootloader goes back to the other slot, which nothing touched.

### 13.1 Chip facts the design rests on

| Fact | Status, source |
|---|---|
| Flash timings at 32-bit parallelism (2.7 to 3.6 V), typical / maximum: one word 16 / 100 us; a 16 KB sector 250 / 500 ms; 64 KB 550 / 1,100 ms; 128 KB 1 / 2 s. Endurance 10,000 erase cycles. This answers Q2. | VERIFIED: DS10314 Rev 8, Tables 45 and 47 |
| The internal 16 MHz clock (HSI) is within 1 % only at 25 C. From -10 to 85 C it can be 8 % slow or 4.5 % fast. That is too loose for 460800 baud next to a boiler, so the bootloader runs from the 25 MHz crystal (L-139): a divider of 3.375 gives 462,963 baud, 0.47 % fast. | VERIFIED: DS10314 Table 39; DERIVED: the divider |
| The watchdog's clock (LSI) runs at 17 to 47 kHz, 32 kHz typical. | VERIFIED: DS10314 Table 40 |
| There are 20 backup registers. A system reset or a power reset does not clear them, and they are powered from VDD or VBAT. Whether VBAT has a battery on the owner's BlackPill is not known, so nothing that must survive switching the machine off is kept there. | VERIFIED: DS10314 section 3.17; UNVERIFIED: VBAT |
| The F411's vector table has 102 entries (16 + interrupts 0 to 85). `VTOR` must be aligned to the number of entries rounded up to a power of two: 128 entries, 512 B. A 512 B header in front of the vector table keeps it aligned. | VERIFIED: PM0214 Rev 10 section 4.4.4, `startup_stm32f411xe.s`, `stm32f411xe.h`; DERIVED: 512 B |
| The chip's ROM bootloader cannot be reached over J1 (F1). | VERIFIED: AN2606 Rev 71 (L-164) |
| STM32duino's `IWatchdog.begin()` writes the start key, then sets the prescaler and the reload value, so it takes over a watchdog that the bootloader already started. The controller calls it within milliseconds of `setup()` (`src/controller/main.cpp:41`), before its 5 s boot grace. | VERIFIED: `IWatchdog.cpp`, `main.cpp` |
| The STM32 core links an image to run at an offset with two board settings. `build.flash_offset` sets both `VECT_TAB_OFFSET` and the linker's `LD_FLASH_OFFSET`. `upload.maximum_size` sets `LD_MAX_SIZE`, and the flash length is `LD_MAX_SIZE` minus the offset. The core's `SystemInit()` writes `VTOR` only when `USER_VECT_TAB_ADDRESS` is defined, and nothing in the core or this repo defines it today, so an image at an offset keeps whatever `VTOR` it was started with. | VERIFIED: `framework-arduinoststm32/tools/platformio/platformio-build.py:149-160, 355`, the variant's `ldscript.ld`, `system_stm32f4xx.c:94-111, 179-180` |
| The module has two app partitions of 6.25 MB each (`default_16MB.csv`). Its image is about 3.09 MB, so two controller builds (about 2 x 160 KB) fit with about 2.8 MB to spare. | VERIFIED: partition file, build sizes; DERIVED: the sum |

These facts are written up in L-165. The reference manual RM0383 could not be fetched, because it is larger than the
fetch tool's 10 MB limit. Three points would come from it, and the design depends on none of them:

1. That an erase stalls only reads from flash, so code that runs from RAM keeps going. 13.6 relies on this for keepalives only,
   and stage 3 checks it.
2. Whether a system reset stops a running watchdog. The bootloader sets the watchdog up first thing either way (13.7).
3. The sector addresses. They are ST's usual F4 layout (DERIVED), and the ST-Link log in stage 1 shows them.

### 13.2 Flash layout

| Region | Sectors | Header | Vector table | Room for the image |
|---|---|---|---|---|
| Bootloader | 0 (16 KB) | none | `0x08000000` | 16,384 B; the link fails beyond that |
| Slot A | 1 to 5 (16 + 16 + 16 + 64 + 128 KB) | `0x08004000` | `0x08004200` | 245,248 B |
| Slot B | 6 and 7 (128 + 128 KB) | `0x08040000` | `0x08040200` | 261,632 B |

The controller is 158,204 B today (T-27), 65 % of slot A, so slot A sets the size limit. Each build is linked for one slot. The
two builds of one commit differ only in their addresses.

### 13.3 Slot header (layout 1)

Each slot starts with a 512 B header, little-endian. The bootloader writes the fixed part when it installs an image. After that,
each flag word is written at most once, and nothing in the header is erased until the slot is installed again. A flag word
counts as set when it is not `0xFFFFFFFF` (erased), whatever it holds, so a write that a power cut tore still counts.

| Offset | Field | Written by, when |
|---|---|---|
| `0x000` | magic `0x31534D47` ("GMS1") | bootloader, last step of the install |
| `0x004` | layout version: 1 | bootloader, install |
| `0x008` | install sequence number: one more than the highest in either slot | bootloader, install |
| `0x00C` | image size in bytes | bootloader, install |
| `0x010` | image CRC-32, as the F411's CRC unit computes it: polynomial `0x04C11DB7`, start `0xFFFFFFFF`, 32-bit words, no reflection, no final XOR | bootloader, install |
| `0x014` | image MD5, 16 B, as sent in `BEGIN` and checked against the received image | bootloader, install |
| `0x024` | the slot the image was linked for: 0 = A, 1 = B | bootloader, install, from the image info block |
| `0x028` | version string, 64 B, padded with NUL (stamps such as `v1.10.0-gaggifree1-1-ge2871df-dirty` are 35 characters) | bootloader, install, from the image info block |
| `0x068` | CRC-32 of `0x004` to `0x067` | bootloader, install |
| `0x080` | confirmed | application, once (13.5) |
| `0x084` | rejected, holding the reason: 1 = crashed, 2 = never confirmed | bootloader |
| `0x088` | 10 boot words, one for each start of an image that is not confirmed. Each holds the cause of the reset before that start: 1 = clean, 2 = watchdog (a failed trial), 3 = watchdog while the bootloader ran (not the image's fault) | bootloader |
| `0x0C0` | 8 activation pairs (`ACTIVATE`, D8), each a new sequence number and its complement. A pair counts only if its two words match, so a torn pair is ignored | bootloader |
| `0x100` to `0x1FF` | reserved, left erased | |

The layout is defined in code by `fork/stm32/lib/boot/src/gm_slots_logic.h`, which wins over this table.
`fork/scripts/build/gm_slot_header.py` mirrors it, and `test/fork/test_slots_logic` checks the two against each other.

A slot is **valid** when all of these hold: the magic is there, the layout is 1, the header CRC matches, the size fits the slot,
the slot field names this slot, and the image CRC matches. The bootloader checks this at every boot; the CRC unit takes about
40,000 words, a few milliseconds. A slot's **sequence number** is that of its last matching activation pair, or else its install
number.

The **image info block** is how the bootloader knows what it received. The application carries an 80 B constant, aligned to 16 B:
two magic words (`"GMII"` and its complement), the block's version, the slot it was linked for, the highest header layout it
writes (1), and its version string. The bootloader finds the block while it reads the image back for the MD5 at `END`. It
refuses an image that has no block, is linked for the other slot, or writes a header layout newer than the bootloader knows
(13.6).

### 13.4 Boot decision

At each reset the bootloader first drives the outputs off and sets up the watchdog (13.7). It then reads the reset cause and
hands it to the application (13.8). Finally it runs one pure function, `decide()`. `decide()` takes the two headers, the mode
word and the reset cause, and returns which slot to start and which flag words to write. It has host tests, and nothing else in
the bootloader makes a decision.

1. If the mode word says **enter update**, clear it and wait for the module (13.6).
2. The **candidates** are the valid slots that are not rejected, highest sequence number first.
3. If the first candidate is **confirmed**, start it. If not, it is on **trial**:
   - This reset is a **failed trial** if it was a watchdog reset (`IWDGRSTF`) and the mode word does not say that the bootloader
     was running (D6). Power-on, brown-out, pin and software resets are not failures. Nor is a watchdog reset before the image's
     first start (no boot word yet), which cannot be its fault.
   - If the failures, this one included, reach **3**, write rejected (crashed) and go to the next candidate.
   - Otherwise, if all 10 boot words are used, write rejected (never confirmed) and go to the next candidate.
   - Otherwise, write the next boot word with this reset's cause and start the slot.
4. With no candidate left, wait for the module, with no time limit.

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

To start a slot, the bootloader:

1. sets the mode word back to empty;
2. sets the watchdog to its longest timeout (prescaler 256, reload 4095: 22 s with the fastest LSI, 62 s with the slowest) and
   reloads it;
3. switches the clock back to the 16 MHz HSI and turns the crystal off;
4. resets the USART, DMA and CRC units through their RCC reset bits, stops SysTick and clears the NVIC;
5. sets `VTOR` to the slot's vector table, loads the stack pointer from it and jumps to its reset handler.

The output pins stay driven off. The application's `setup()` drives them off again as its first step.

### 13.5 Confirming a trial (D5)

The application confirms its own slot once, in the slot builds only (`GM_STM32_SLOTS`), when all of these hold:

- at least 60 s have passed since boot;
- every task watchdog mark has stayed fresh the whole time;
- the module's ping arrived within the last 5 s (`lastPingTime`). The module pings only when the protocol versions match (F2);
- pump and valve are off.

It then programs the confirmed word: unlock, 32-bit parallelism, one word, lock. That stalls the chip once, for 16 to 100 us
(13.1). This word is the only flash write the application ever makes (D2). If its own header is not valid, it writes nothing.

### 13.6 The update over J1

The module keeps upstream's sender, `UartOtaSender`, with its framing and its timeouts: 1.5 s for each answer, 10 s for `END`,
and 8 retries. Both ends add two commands, which D11 allows.

| Request | Bytes | The application | The bootloader |
|---|---|---|---|
| `INFO` (new) | `[0x05]` | answers from the two headers | answers from the two headers |
| `BEGIN` | `[0x01][size][md5]` | machine idle: outputs off, mode word "enter update", reset, **no answer**. Not idle: `BAD_STATE`, value 1 | starts or resumes the transfer into the free slot |
| `DATA`, `END`, `ABORT` | as upstream | `BAD_STATE` (`ABORT`: OK), as the refusal does today | as upstream, see the timing below. `ABORT` drops the transfer and the slot stays invalid |
| `ACTIVATE` (new) | `[0x06][slot][md5]` | as `BEGIN` | if that slot is valid, confirmed and not rejected, and holds that MD5: writes the next activation pair (one more than the highest sequence number), answers OK and resets |

For the application, **idle** means pump power 0, valve closed and heater setpoint 0, which is what the module's Standby sends.
Stage 2 checks that it does. In the slot builds this handler replaces the refusal receiver (T-07, L-150);
`controller-stm32-blackpill` keeps the refusal.

The **free slot** is the slot the application is not running from. In the bootloader it is the slot that `decide()` would not
start, or A when there is no candidate. Both ends use the same function. From bootloader v3 (T-58, waits for the T-54 reflash)
the bootloader refuses `BEGIN` with `BEGIN_FAILED`, reason 2, while the free slot holds the only confirmed image: that is the
case while the newest image runs on trial, and a transfer would erase the fallback before the new image had proved itself.

The `INFO` answer starts with the usual 6 B response, `[0x85][OK][layout 1]`, so a sender that reads only 6 B is not confused.
The rest is about 130 B:

- who answers: 0 = application, 1 = bootloader;
- the running slot (0xFF in the bootloader) and the free slot;
- the bootloader's version, a constant at a fixed address at the end of sector 0;
- for each slot: valid, confirmed, rejected and why, boot words used, failures, sequence number, size, MD5 and version string.

The bootloader speaks the transport's keepalive (F3): every 250 ms, or every 50 ms while it does not hear the module. It drops
frames on every channel except the OTA channel.

**Timing, settled (SQ-02 8.4 item 3):**

1. The application does not answer `BEGIN`. It resets into the bootloader, which is listening within milliseconds. The sender
   sends `BEGIN` again after 1.5 s, and the bootloader answers at once: nothing is erased at `BEGIN`.
2. A `BEGIN` with the same size and MD5 as the transfer under way is a duplicate, not a restart. It is answered OK and nothing
   is lost. The next `DATA` then arrives at the wrong offset and gets `BAD_OFFSET` with the expected offset, from which
   upstream's sender carries on. The same rule resumes a transfer after the module restarts. A `BEGIN` with another size or MD5
   starts again from offset 0.
3. Each sector is erased when the first `DATA` for it arrives, before that chunk is written. The slot's first sector holds the
   header and is erased first, so the slot is invalid from the first erase on. The longest wait for one answer is one 128 KB
   erase, up to 2 s, which is longer than the sender's 1.5 s. The sender then sends the chunk again. The bootloader answers the
   first copy when the erase ends and acknowledges the repeat again, which is upstream's rule for a repeated chunk. At most two of
   the eight retries are used.
4. The first `DATA` (offset 0, the vector table) is checked before anything is erased: the initial stack pointer must be inside
   SRAM and the reset handler inside the free slot. A build for the other slot is refused there (`WRITE_FAILED`).
5. The bootloader copies itself to RAM and runs from there, with its vector table in RAM. So during an erase it still receives
   and sends keepalives (DERIVED, 13.1), and the module's 1 s link timeout does not run out. If the bench shows otherwise,
   step 3 still carries the transfer, and the module only logs a link drop.
6. At `END` the bootloader reads the image back from flash for the MD5. MD5 of 160 KB takes about a tenth of a second at
   25 MHz (DERIVED), well inside the sender's 10 s. It finds the image info block, computes the CRC-32, writes the header's
   fixed part and then the magic, answers OK and resets 100 ms later. If a check fails, it answers `VERIFY_FAILED` with a reason,
   leaves the slot invalid and starts the newest valid slot.

A transfer of 160 KB takes about 160 chunks of 22 ms on the wire, plus the answers and 2 to 5 s of erases: about 10 s in all
(DERIVED; F6 estimated 10 to 20 s).

### 13.7 Outputs and watchdog during an update

- The bootloader's first instructions drive PA15 (heater), PA8 (SSR2), PA1 (pump) and PC13 (valve) low as push-pull outputs.
  All four switch their load on with HIGH (`GaggiuinoV3Outputs.h`). A host test keeps the bootloader's list equal to
  `GAGGIUINO_V3_OUTPUTS`. The pins float only from reset to these instructions. Today they float until the C runtime and the
  core's start-up reach `setup()`, which takes longer (R-07).
- Next it starts the watchdog and sets it to about 8 s (prescaler 256, reload 1000: 5.4 s with the fastest LSI, 15 s with the
  slowest), whether or not the reset left it running. Its main loop reloads it. That is longer than any single erase (2 s), so
  even a stalled CPU (13.6 step 5) cannot trip it.
- The bootloader never switches an output on. The heater stays off for the whole update, so the boiler temperature
  cut-offs have nothing to watch. The application's cut-offs, link-loss stop, fail-safe and task watchdog do not change.
- The application enters the bootloader only through `BEGIN` or `ACTIVATE`, only when idle, and only after `stopOutputs()`.
- While the bootloader waits for the module, it gives up after **30 s without a valid frame** (keepalives count) and starts the
  first candidate. With no candidate it keeps waiting, outputs off. Stage 2 counts update requests only (13.16).

### 13.8 Backup registers and reset flags

- BKP0R to BKP16R stay T-15's post-mortem record (F4).
- BKP17R is the mode word. The application writes "enter update" before it resets. The bootloader writes "in bootloader" while it
  runs and clears it just before it starts a slot. A watchdog reset while "in bootloader" is set is the bootloader's own and does
  not count against a slot.
- BKP18R holds `RCC_CSR` as the bootloader read it at this reset, and BKP19R holds its complement. The bootloader then clears
  the reset flags, so the next reset shows only its own cause. In the slot builds the post-mortem (`gm_postmortem_boot()`) takes
  the reset cause from BKP18R when BKP19R matches, and from `RCC_CSR` otherwise, as it does today. This is the only change to
  T-15.

### 13.9 What the module does at start (D1, D7, D8, D10)

Once after each module boot, the module checks the controller. It does this in a task of its own, so the web UI stays up, and
waits until J1 is up. The application acts only with the machine idle (D1), and since T-35 (13.18) the module keeps it idle
for the check: the startup mode, and the auto-wakeup's switch to Brew, wait until the check has decided, for at most 60 s
unless an install has started (13.18), so
at start the machine is still in Standby and the update goes ahead at once. While a transfer runs the module raises the same
`ota:update:start` and `ota:update:end` events as upstream's update.

1. Send `INFO`. If nothing answers, the controller has no slot support (the current refusal ignores unknown commands): log it and
   stop.
2. If the application answers and its running slot holds the module's build for that slot (same MD5), the controller is up to
   date: stop.
3. Take the free slot from `INFO`, and the module's build for that slot. If the free slot already holds that MD5:
   - and it is rejected, log the reason and stop. The module never sends a rejected image again on its own (D7);
   - otherwise it is an earlier confirmed image, for example after the module went back to an older release: send `ACTIVATE`
     (D8). If the bootloader refuses it because the slot's 8 activation pairs are used up, send the build into that slot
     instead, once, unless the other slot runs a trial (T-76, 13.18).
4. If the free slot holds another build, the only confirmed one, and the current build runs on trial, send `ACTIVATE` for the
   free slot first, wait for its application and plan again: the trial's slot is then the free one, and the confirmed build
   is never erased (T-58). The bootloader on the board (v2) would let the transfer erase it. If the switch back fails other
   than as busy (for example the slot has no activation left), send nothing and follow up the trial's slot as in step 6, so
   that a bootloader left waiting gets its `ABORT` (T-79, 13.18).
5. Otherwise send that build with `UartOtaSender::run()`.
6. After a transfer or an activation, send `INFO` every second until an application answers, which ends the check and lets the
   startup mode go (T-35), then every 10 s for up to 5 minutes in all, and log whether the new slot was confirmed or rejected.
   If the bootloader answers instead, it waits after a failure: send `ABORT` once if it holds a slot it can start, and
   otherwise send no `INFO` for 40 s at a time, so that asking never keeps it in update mode (T-37, 13.18).

If the machine is not idle when the check wants to send (the owner pressed Brew during the check, or the check took over 60 s),
the module waits for Standby, as before T-35. If the application refuses `BEGIN` or `ACTIVATE` because the machine is busy,
the module plans and tries again 5, 10, 20, 30, 30 and 30 s after each refusal, and only after that waits for its next start
(T-76, 13.18).

### 13.10 Failure cases

| Case | What happens | How it ends |
|---|---|---|
| Transfer cut: J1 unplugged, or the module stops | the bootloader waits, outputs off | after 30 s of silence it starts the newest valid slot. The half-written slot has no magic. The module sends again at its next start |
| Module reset mid-transfer | the module is back within seconds and sends `INFO`, then the same `BEGIN` | the duplicate `BEGIN` resumes the transfer (13.6 step 2) |
| Power cut during an erase | the sector may be half erased | the slot fails its magic, header CRC or image CRC. The other slot starts at power-on, and the module sends again at its next start |
| Power cut while writing the image or the header | no magic yet, or a torn magic | as above |
| Power cut while confirming | a torn confirmed word | counts as confirmed: the image had run 60 s in good health |
| Power cut while writing a boot word, the rejected word or an activation pair | a torn word | a torn boot word counts as a boot, not a failure. A torn rejected word counts as rejected. A torn activation pair is ignored, and the old order stays |
| Bad image: MD5, image info, wrong slot, newer header layout | refused at the first `DATA` or at `END` | the slot stays invalid and the newest valid slot starts. The module logs it and tries at its next start |
| Crash during a trial: fail-safe stop, fault or task stall | watchdog reset, one failure counted | at the third failure the slot is rejected and the other slot starts. The module logs it and does not send it again (D7) |
| Machine switched off during a trial | power-on reset, not a failure | the trial goes on. After 10 unconfirmed boots the slot is rejected |
| Rejected image | it stays in its slot with its MD5 and reason | the module skips it while it carries that MD5. A module release with a different controller build, or the ST-Link, moves on |
| Module back to an older release | the other slot may hold its build, confirmed | `ACTIVATE`, with no transfer. Otherwise a normal transfer. After 8 such switches the slot has no activation left: the module sends the build into it instead, which renews them (T-76) |
| Update while a trial runs | the free slot is the confirmed fallback | since T-58 the module switches back to the fallback with `ACTIVATE` and sends into the trial's slot, so a confirmed image always stays. Two slots cannot keep three images, and the unproven one goes. Bootloader v3 also refuses such a `BEGIN` |
| A bug hangs the bootloader | its watchdog resets it, not counted against a slot | if it repeats, only the ST-Link brings the board back. The bootloader is the one part the link cannot fix |
| No valid slot | the bootloader waits for good, outputs off | the module's start check sends the slot A build |

### 13.11 The frozen path (D11)

None of these may change between releases, or an older controller or bootloader can no longer be brought up to date:

- the J1 framing (COBS, CRC-16, 460800 baud) and the keepalive format;
- the OTA channel number (1);
- the command codes and request layouts of `BEGIN`, `DATA`, `END`, `ABORT`, `INFO` and `ACTIVATE`, and the 6 B response;
- the `INFO` layout. New fields may only be appended, under a new layout number;
- the version field of the controller's system info;
- the slot addresses, slot header layout 1 and the image info block;
- the meaning of BKP17R to BKP19R.

The bootloader is updated only over the ST-Link, so everything it reads is frozen by definition.

**Guard (T-33).** `test/fork/test_frozen_link` compiles upstream's `UartTransport.cpp` and compares what it sends and accepts with
recorded bytes: the framing, both keepalives and their timing, the OTA channel, the six requests, the answers, the chunk and
status values, the baud rate constant, a new command in upstream's list, and the version field in `gaggimate.proto` and
`.options`. Run it after every upstream merge. A failure is not a reason to update the bytes: either keep the old form in the
fork, or flash the bootloader and a slot over the ST-Link together with the module's new firmware, and record the new bytes
in that same commit. It does not check how `GaggiMateClient` opens the port (8N1), or the slot layout and backup registers,
which are the fork's own and which no merge touches.

### 13.12 Builds and files

- **`env:stm32-bootloader`** (new). No Arduino: CMSIS and the LL headers only, C++ without exceptions, RTTI or heap. Sources
  in `fork/stm32/bootloader/`. `board_upload.maximum_size = 16384`, so the link fails if the bootloader outgrows sector 0. F6
  estimated 6 to 10 KB: framing, MD5 (a small public-domain implementation), UART with DMA receive, flash, the CRC unit and
  `decide()`.
- **Shared pure headers**, host-tested. The slot header and `decide()` go in `fork/stm32/lib/boot/src/`, for the bootloader
  and the slot builds. `INFO` and `ACTIVATE` go in `lib/NanoPbComm/src/uart/` next to `UartOta.h`, because the module uses them
  too. The framing comes from `UartFraming.h` unchanged.
- **`env:controller-stm32-blackpill-a` and `-b`** (new), each `extends = env:controller-stm32-blackpill`. Slot A sets
  `board_build.flash_offset = 0x4200` and `board_upload.maximum_size = 0x40000`; slot B sets `0x40200` and `0x80000`. Both add
  `-DGM_STM32_SLOTS`, the slot number and `-DUSER_VECT_TAB_ADDRESS`, so that `SystemInit()` sets `VTOR` to the slot's vector
  table itself (13.1); the bootloader sets it before the jump as well. A post-build script writes `firmware.bin`, the image the module sends, and `slot.bin`,
  the header and image, confirmed, sequence 1, for the ST-Link. Uploading a slot env writes `slot.bin` at the slot's address and
  erases the other slot's first sector, so the flashed image is the only valid one.
- **`env:controller-stm32-blackpill`** stays as it is, linked at `0x08000000`. Flashing it over the ST-Link overwrites the
  bootloader and returns the board to today's layout. That is the way back from this whole feature.
- **Module.** A new `fork/scripts/build/build_controller_images.sh`, like `build_webui.sh`, builds the two slot envs one after the other.
  It copies both `firmware.bin` files into `src/display/controllerimages/` (git-ignored), with a generated header of their sizes,
  MD5s, version and commit. `env:display-headless-n16r8` gets `-DGM_CONTROLLER_SLOTS` and a pre-build hook modelled on
  `embed_webui_pre.py`. With no images, it builds without the feature and says so. With images from another commit than its
  own, it stops the build (D10). The images are linked into the module's firmware with `.incbin`, as `web_ui_blob.S` does, and
  the sender reads them straight from flash. `GM_OTA_NO_CONTROLLER_UPDATE` stays, so upstream's download path stays off, and no
  web UI change is needed (D1).
- **Release.** `fork/scripts/release/release_fork.sh --build` runs `build_controller_images.sh` before the module's build. What a release
  ships for the ST-Link, such as the bootloader and slot A as one file, is settled in stage 3 with releasing.md.
- The stock envs (`controller`, `display`, `display-headless-8m`) see none of this.

### 13.13 Tests and stage gates

- **Host tests** (stages 1 and 2):
  - `decide()` against the table in 13.4 and every torn-word case;
  - the header CRC and the image info parser;
  - the bootloader's receive state machine: duplicate `BEGIN`, resume, erase points, repeated chunk, the refusal at offset 0,
    the checks at `END`;
  - `INFO` encoding and decoding;
  - the output pin list against `GAGGIUINO_V3_OUTPUTS`;
  - the Python header writer against the C++ reader on one fixed image.
- **Stage 1 bench** (ST-Link, mains unplugged): flash the bootloader and the slot A build. The board boots normally through the
  bootloader. A T-15 test fault is still reported with the right reset cause, now read through BKP18R. An SWD poll shows the
  outputs off from the first instructions.
- **Stage 3 bench**: the interrupted updates in 13.10, with `fork/scripts/bench/outputs_poll.tcl` watching the outputs, and a check
  that keepalives continue during an erase (13.6 step 5).

### 13.14 For the owner to confirm

These numbers are the agent's proposal:

- 3 failed trials before a revert;
- 10 unconfirmed boots;
- confirm after 60 s;
- 30 s of silence before the bootloader gives up waiting;
- an 8 s watchdog in the bootloader.

One change touches existing code: in the slot builds, T-15's post-mortem takes the reset cause from BKP18R (13.8).

The owner answered "continue" on 2026-12-07, taken as these defaults (T-30).

### 13.15 Stage 1 as built (T-30, 2026-12-07)

Built, host-tested and run on the board on 2026-12-07, off mains (T-30 (#122), L-168): the board boots through the
bootloader, a trial image confirms itself after 60 s with the module, a test fault reports `reset=iwdg` through BKP18R,
and SWD reads show the four outputs low. Since then the BlackPill runs bootloader v1 and slot A.

**Bootloader**, `env:stm32-bootloader`, sources in `fork/stm32/bootloader/`:

- No framework: the platform's bare builder, CMSIS registers only. `fork/scripts/build/stm32_bootloader_build.py` adds the CMSIS and device
  include folders of two packages the controller env already installs, the C++-only flags and `-nostartfiles`. It uses
  1,844 B of sector 0, about 11 %. PlatformIO's own size line says 0 B because the sections have their own names, so read the
  linker's `Memory region` lines instead. The info words `GMBL`, version 1, sit at `0x08003FF0`.
- `vectors.c` holds the 16 system vectors. `boot_start.cpp` holds `Reset_Handler` and the fault handler. Both run from flash,
  in the `.boot` section. `bootloader.ld` puts everything else (1,544 B of code, constants and data) in SRAM, loaded from flash.
  It also fails the link if there is a static constructor, if the info words are missing or if less than 4 KB of stack is
  left.
- `Reset_Handler` checked in the disassembly: the GPIOA and GPIOC clocks; then for PA15, PA8 and PA1 the `BSRR` reset bits
  (10th instruction), push-pull, no pull and output mode (22nd); then the same for PC13; then the watchdog (prescaler 256,
  reload 1000); then the copy and the call into SRAM through a long call. Nothing is read from SRAM before the copy. Each
  value is an immediate or in the `.boot` literal pool. After a change to `boot_start.cpp`, check this again with
  `arm-none-eabi-objdump -d -j .boot`.
- `boot_main.cpp`: the reset cause goes to BKP18R and BKP19R, the flags are cleared, and BKP17R is set to "in bootloader"
  (13.8). Then each slot is checked: `checkHeader()`, the vector table, and the image CRC with the CRC unit. Then
  `decide()` runs and its flag words are written, 32 bits at a time, skipping a word that is already set. Then the slot
  starts (13.4). An update request (BKP17R "UPDT", which nothing writes before stage 2) waits 30 s and then starts the first
  candidate. With no candidate it waits for good, with the outputs off.

**Slot builds**, `env:controller-stm32-blackpill-a` and `-b`, as 13.12:

- Slot A is 159,660 B of flash and 28,852 B of RAM. Its image is 160,180 B, 65 % of slot A. `SystemInit()` writes
  `VTOR = 0x08004200` (checked in the disassembly).
- `fork/scripts/build/stm32_slot_image.py` writes `slot.bin` after each build: confirmed, sequence 1. With `GM_SLOT_TRIAL=1` in the
  environment it leaves the image on trial instead. It also replaces the upload's `program` command: write `slot.bin` at the
  slot's address, verify it, erase the other slot's first sector (6 for A, 1 for B), reset. It refuses any upload protocol
  but the ST-Link, because another one would write the image over the bootloader.
- `src/controller/stm32_image_info.cpp` holds the image info block `gm_image_info`, which carries the version stamp, and
  `fork/stm32/lib/runtime/src/gm_slots.cpp` holds `gm_slots_poll()`, which the loop task calls after each pass. At the first pass it logs one line, for example
  `slot A: image v0.0.0-g..., seq 1, on trial, 1 boots on trial (0 failed), bootloader v1` (`v0` means no bootloader was
  found). After 60 s, the first time `GaggiMateController::slotConfirmReady()` is true, it writes the confirmed word and logs
  `slot A confirmed after N s`. `slotConfirmReady()` is true when J1 is connected, a ping or control message came within 5 s,
  there is no error, the pump power is 0 and the valve is closed. After the write it resets the flash data cache, which may
  still hold the erased word.
- Post-mortem: `gm_postmortem_boot()` takes the reset flags from BKP18R when BKP19R holds their complement, then zeroes both.
  An assertion keeps the record within BKP0R to BKP16R.

**Where the build differs from 13.1 to 13.14:**

- The bootloader also checks the image's vector table (`vectorTableFits()` in `gm_slots_logic.h`): the stack pointer must be
  in SRAM, and the reset handler must be Thumb code inside the image. `gm_slot_header.py` checks the same before it writes
  `slot.bin`. So the bootloader never jumps into an image that has a valid CRC but is not a program for that slot.
- `startSlot()` also turns the PWR clock off again. Stage 1 never leaves the 16 MHz HSI and has no UART or DMA, so it has no
  clock or peripheral of its own to undo.
- The version field is 64 B (13.3), and a watchdog reset before an image's first start does not count (13.4). Both changes
  were made earlier in stage 1.

**Flashing**, with the ST-Link connected and the machine unplugged at the wall:

```
python -m platformio run -e stm32-bootloader -t upload
python -m platformio run -e controller-stm32-blackpill-a -t upload
```

The first command writes sector 0 only. Until the second one runs, the bootloader finds no valid slot and waits with the
outputs off. The way back is `python -m platformio run -e controller-stm32-blackpill -t upload`, which overwrites the
bootloader.

### 13.16 Stage 2 as built (T-31, 2026-12-08)

Built and host-tested, **not flashed and not run** (T-31 (#123), L-169). Stage 3 runs it on the board with the owner.

**Shared protocol**, `lib/NanoPbComm/src/uart/UartOtaSlots.h`: the command codes `INFO` (`0x05`) and `ACTIVATE` (`0x06`), the
`INFO` answer, the reason values that refusals carry, what the application does with each request (`appAction()`), and the
module's choice (`planUpdate()`). The `INFO` answer is 198 B: the 6 B response (`[0x85][OK][layout 1]`), then who answers,
the running slot, the free slot, the bootloader's version, and per slot its flags (valid, confirmed, rejected), reject reason,
boot words, failures, sequence number, size, MD5 and the whole 64 B version field. 13.6 estimated about 130 B with a shorter
version. `fork/stm32/lib/boot/src/gm_slots_ota.h` turns a slot header into that answer for both ends.

**Bootloader v2** (`BL_VERSION` 2; v1 was stage 1):

- `boot_main.cpp` drives PA2, J1's TX, to the UART's idle level (high) right after the reset cause, on every path. Before, the
  line floated from reset until the application opened USART2 about 5 s later, and for as long as stage 1's bootloader
  waited. Where `decide()` says wait, `boot::runUpdate()` takes over; stage 1's 30 s wait is gone.
- `boot_update.cpp`, the update mode: the 25 MHz crystal (HSI if it does not start), SysTick polled for milliseconds,
  USART2 at 460800 baud (`BRR` 54, 462,963 baud) with DMA1 stream 5 channel 4 filling a 4 KB ring, flash erase and program
  with read-back. The wait for an erase polls the link, so keepalives go on (13.6 step 5). A request that arrives while the
  flash is busy is dropped, and the sender's retransmit gets the answer to the first copy. That avoids a second answer that
  upstream's sender would take for the next chunk's. The update mode always ends in a reset, never in a jump, so the next
  boot's `decide()` runs on what is in flash.
- `gm_boot_link_logic.h`: UartTransport's frames and keepalive rules. One addition: it listens for 300 ms before its first
  keepalive, so that after the application's reset the module, still sending every 250 ms, is heard first. The first
  keepalive then already says the bootloader hears the module, and the module does not drop the link.
- `gm_boot_receiver_logic.h`: the receive state machine of 13.6 (duplicate `BEGIN`, erase on the first chunk of each sector,
  the vector table check at offset 0, repeated chunks, the checks at `END`, header fixed part then magic, `ACTIVATE` with the
  next activation pair) and `INFO`. `gm_md5.h`: MD5 after RFC 1321. `gm_slots_logic.h` gained the sector table,
  `freeSlotFor()` and `bootloaderVersion()`.
- 8,100 B of sector 0 (49 %); the linker's RAM line says 13,552 B including the copy to SRAM.

**Slot builds** (`GM_STM32_SLOTS`): `UartOtaReceiverStm32.cpp` answers on the comms task. `INFO` comes from both headers,
each checked as the bootloader checks it, with the CRC unit (`gm_slots_info()` in `gm_slots.cpp`). `BEGIN` and
`ACTIVATE` call `gm_slots_prepare_update()` in `main.cpp`, that is `GaggiMateController::slotEnterUpdate()`. It is idle when
the pump power is 0, the valve is closed, no heater has a setpoint and no autotune runs, and then it calls `stopOutputs()`.
Then `gm_slots_enter_bootloader()` masks interrupts, writes BKP17R "enter update" and resets, with no answer. If not idle,
the answer is `BAD_STATE`, reason 1 (busy). `DATA`, `END` and `ABORT` get what the refusal gives. Checked: the module's
Standby sends heater setpoint 0 (`Controller::getTargetTemp()` returns 0 in `MODE_STANDBY`). `controller-stm32-blackpill`
keeps the refusal.

**Module** (`GM_CONTROLLER_SLOTS`, `display-headless-n16r8`):

- `fork/scripts/build/build_controller_images.sh` builds `-a` and `-b` and copies their `firmware.bin` to
  `src/display/controllerimages/` (git-ignored). It refuses to run with `PLATFORMIO_BUILD_FLAGS` set, so a test-fault build
  cannot ride along.
- `fork/scripts/build/embed_controller_images_pre.py`, a pre-build hook after the version stamp, runs
  `fork/scripts/build/embed_controller_images.py`: it checks the pair with `gm_slot_header.py`'s checks and writes
  `controller_images_blob.S` (`.incbin` into `.rodata.embedded`, as the web UI is) and `controller_images.h` (sizes, MD5s,
  version). Images whose version is not the module's own stop the build (D10). With no images it writes a stub, warns, and
  the module does not update the controller.
- `src/display/core/ControllerSlots.cpp`, started from `src/display/main.cpp`: 13.9 in a task of its own. It waits for J1,
  sends `INFO` (three tries; no answer means no update support), runs `planUpdate()`, waits for Standby if the application
  answered, then sends `ACTIVATE` or the image between `ota:update:start` and `ota:update:end`, and asks `INFO` every 10 s for
  5 minutes. Each step goes to the serial log and, with `GM_REMOTE_LOG`, into the controller log at
  `/api/controller/log` as `[module] controller update: ...`.

**Where the build differs from 13.6 to 13.12:**

- **The 30 s give-up counts update requests, not keepalives** (13.7 said keepalives count). A module that stays connected but
  sends no request, for example after it gave up on an error, would otherwise keep the machine stopped in the bootloader
  until a power cycle. An `ABORT` makes the bootloader leave at once. With no slot that can start, it still waits for good.
- **PA2 is driven high from the bootloader on** (above). The application gets the chip as a reset leaves it, apart from the
  four outputs, the watchdog and this pin.
- **The module does not call `UartOtaSender::run()`.** Its OTA channel callback is private and keeps 6 B of each answer, too
  little for `INFO`, and changing it would move line numbers in a file the stock display builds compile. `ControllerSlots`
  takes the OTA channel over once J1 is up (upstream's sender is not used in this build, `GM_OTA_NO_CONTROLLER_UPDATE`) and
  does the same stop-and-wait with the same numbers: 1.5 s per answer, 10 s for `END`, 8 retries.
- **The bootloader is v2, and the `INFO` answer is 198 B** (above).
- Not done: `fork/scripts/release/release_fork.sh` does not call `build_controller_images.sh`. There are no releases (D-14); stage 3
  settled what ships (13.17).

**The T-30 link flapping.** While the stage 1 bootloader waited, the module logged `link down` and `link up` every 1 to 2 s.
The module counts the link up only after a frame that passes COBS and the CRC-16 and says the peer hears it
(`UartTransport::handleFrame()`), so it read valid frames from a wire that nothing drove: PA2 floated. Random noise passes the
CRC once in 65,536 frames, so the likelier source is the module's own keepalives coupling from its TX wire into the floating
RX wire of the same cable: an echo of its own keepalive says it hears itself. DERIVED from the code, not measured. Stage 2
removes the floating line (PA2 driven from the bootloader on, USART2 in the update mode) and speaks the keepalive while it
waits. Stage 3 checks that the link stays up with no flapping while the bootloader waits.

**Before stage 3.** The board runs bootloader v1 and slot A at `4966f5a`, whose receiver refuses everything and ignores
`INFO`. A module with this stage would log `no answer to INFO` and send nothing. So stage 3 starts by flashing bootloader v2
and a stage 2 slot A over the ST-Link (13.15's two commands), then a module built from a later commit, so its images
differ from the controller's.

### 13.17 Stage 3, the bench (T-32, 2026-12-08)

Run on the owner's machine with the owner, **mains unplugged** (`Detected ZC frequency: 0Hz` at every boot), the ST-Link and
the module's USB-C on the PC and **J1 connected the whole time**, also while the module was flashed (the owner will not unplug
J1: four loose wires at the module; L-167 flashed the same way). L-171 has the figures. Builds: bootloader v2 and slot
A at `7c487d7`; module at `7c487d7` (the "older release") and at `8edc163` (images `8edc163`); a module at `6c5823a` carrying
crash-loop images. Modules were flashed with esptool from saved builds; the four outputs were read over SWD with
`fork/scripts/bench/outputs_poll.tcl`, the slot headers with `fork/scripts/bench/slots_read.py`.

**Start-up update (D1).** The module asks `INFO`, waits for Standby, and sends the build for the free slot: 161,268 B in 9 s
including the two 128 KB erases (about 1.6 s each, visible as the slow 10 % steps), with no `DATA` retry. `BEGIN` and
`ACTIVATE` are answered at the first retry after 1.5 s, as 13.6 step 1 says. The trial confirms after 60 s and the module's
follow-up logs `slot B runs v0.0.0-g8edc163, confirmed`. The link never dropped during a transfer, erases included
(keepalives from RAM, 13.6 step 5); it drops only for the 4 to 5 s the application takes to open the UART after the reset into
the new slot. The System page's data (`res:ota-settings`) gives the same version for both boards.

| 13.10 case | How it was staged | Result |
|---|---|---|
| Module reset mid-transfer | module held in reset 5 s at 64 % | it came back to `bootloader waits`, sent the same `BEGIN`, resynced from 0 to 103,424 and finished; verified, confirmed |
| Transfer cut, the module stops | module held in reset 40 s at 40 % | the bootloader started slot A 30 s after the last request; the module sent again from 0 at its start |
| Power cut during an erase | SWD reset 200 ms into the erase of sector 6, then of sector 7 (at 81 %), `fork/scripts/bench/reset_during_erase.tcl` | slot A started, slot B invalid; the module got `bad state` from the application, sent `ABORT` and stopped; it sent again at its next start |
| Power cut while writing the image | owner pulled both USB cables with slot B 40 % written (the module held in reset) | power-on reset, slot A started, slot B invalid; the module sent again |
| Machine switched off during a trial | owner pulled both USB cables 19 s into a trial | `reset=por,bor,pin`, a clean boot word, the trial went on and confirmed |
| Trial never confirmed | 10 SWD resets 15 s apart during a trial | 10 clean boot words, then `REJECTED (never confirmed)` and slot A |
| Crash during a trial | a slot B build that faults 20 s after every boot | two failure boot words, rejected (crashed) at the third crash, slot A |
| Rejected image | module restarted after each rejection | `holds this build, rejected ...: not sent again (D7)`; a module with another build replaced it |
| Module back to an older release | module `7c487d7` flashed over `8edc163` | `ACTIVATE` slot A with no transfer, activation pair sequence 3, confirmed (D8) |
| No valid slot | both slot headers erased over SWD | the bootloader waited; the module sent the slot A build; confirmed |

Outputs: all four low and driven (mode 1) in every bootloader wait, transfer, erase reset, crash loop and revert (one 60 s, one
240 s and several 60 to 150 s polls). The heater pin went high only in normal operation: the module starts in the owner's
startup mode, Brew, and the controller heated until Standby came, or after an install while the module was still in Brew.

**The T-30 link flapping is gone.** With bootloader v2 waiting and no slot, the link stayed up for over a minute with one
`down`/`up` pair 27 ms apart at the reset. While the ST-Link held the chip in reset to flash it (all pins floating) the module's
link flapped again every 4 to 5 s, which supports the floating-PA2 explanation (13.16).

**Findings.**

- **Startup mode Brew delays the update** (fixed by T-35, 13.18). The module waits for Standby while the application runs
  (D1). With the owner's `startupMode` Brew that is the 15 min standby timeout or a press of Standby. When the bootloader
  already waits (a module restart mid-update, no valid slot) the module sends at once, and after the install the machine
  carries on in the module's mode, as after a power-on. The bench sent Standby over `/ws` (`req:change-mode`).
- **The module's rejection note undercounts crashes** (fixed by T-35, 13.18). After three crashes it says `2 failed trials`:
  the third crash is written as the rejected word, not as a boot word, and the note counts boot words. Cosmetic.
- **One follow-up note did not appear.** After the 5 s reset case the trial confirmed (log and header) but the module did not
  log `slot B runs ..., confirmed`; the PC slept about two minutes later, and the same situation (module started while the
  bootloader waited) logged it correctly in the no-valid-slot case. Not reproduced.
- **The T-12 test fault fires once.** It skips the fault when the boot finds a post-mortem record, so a trial crashed once
  and then confirmed. `-DGM_STM32_TEST_FAULT_EVERY_BOOT` (test builds only, `gm_postmortem.cpp`) faults at every boot.

**Not staged, so not verified on the board:** a power cut during the confirm word, a boot word, the rejected word or an
activation pair (microsecond windows; host tests cover torn words); a bad image refused at the first `DATA` or at `END` (MD5,
wrong slot, newer layout; host tests only); an update while a trial runs; a bootloader that hangs; J1 pulled mid-transfer
(the module held in reset stands in). A real power cut during an erase was not timed: the SWD reset cuts the erase off the
same way, but with a software reset cause. Several power cuts within one trial were not done: one power cut and ten SWD resets
were.

**What ships (T-32 item 5, settled).** The module's embedded images are the controller's only update path (D10), and a module
built without them only warns. So if releases come back, `fork/scripts/release/release_fork.sh --build` must run
`fork/scripts/build/build_controller_images.sh` before the module, and its checks must refuse a module image that does not embed both
slot builds of the tag; its controller asset (the layout without a bootloader) should become the bootloader and slot A
images for the ST-Link. Not done now: there are no releases (D-14). Proposed as T-34.

**On the machine since 2026-12-08:** bootloader v2; slot A `7c487d7` (confirmed, activation sequence 3) as the fallback; slot
B `8edc163` (sequence 5, confirmed), running; module `8edc163`.

### 13.18 The update before the startup mode (T-35, 2026-12-08)

Two findings of the bench (13.17) that the owner wanted fixed (T-35 (#127), L-173). Module only (`GM_CONTROLLER_SLOTS`, `display-headless-n16r8`):
no change to the `INFO` layout, the bootloader or the controller, and the stock display builds compile what they did.

**The startup mode waits for the check.** Upstream's `Controller::onSystemInfo()` applies the startup mode the first time the
application answers, about half a second before `ControllerSlots` asks `INFO`; with the owner's Brew the update then waited
for Standby. Now `Controller::onSystemInfo()` and `AutoWakeupPlugin::checkAutoWakeup()` (both upstream's files, a guarded
`#ifdef` each) ask `ControllerSlots::holdMode()` first. While the check runs, a mode other than Standby is held
(`src/display/core/StartupModeHold.h`, pure, `test/fork/test_startup_mode_hold`), and the machine stays in the Standby that
`Controller::setup()` starts in: `updateControl()` sends heater setpoint 0, pump power 0 and the valves closed, which is what
`slotEnterUpdate()` takes as idle. `ControllerSlots::loop()`, called from the Arduino loop (`src/display/main.cpp`) where the
startup mode used to be applied, switches to the held mode when:

- the check decides: up to date, rejected (D7), no answer to `INFO`, or the first `INFO` answer from an application after
  `ACTIVATE` or a transfer. That is the new build after its restart, or the old one after a refusal or a revert. The follow-up
  asks every second until then, and every 10 s after, as before; the hold does not wait for the 60 s confirm;
- or 60 s have passed since the first hold (`StartupModeHold::LIMIT_MS`) and the check has not sent `ACTIVATE` or `BEGIN`
  yet, so that a stuck check never keeps the machine cold. The check then waits for Standby, as before T-35. Since T-58 the
  limit does not cut an install short: from `ACTIVATE` or `BEGIN` until an application answers, the mode stays held, so it is
  never applied to whichever build answers first. The install ends on its own: the transfer gives up after its retries and
  the follow-up after 5 minutes, which bounds how long a controller that never comes back keeps the machine in Standby.

The held mode is dropped, and the machine stays in Standby, when something else decides first:

- any other change of mode (`controller:mode:change`): the owner pressing Brew or Standby, a plugin, the standby timeout. The
  owner's choice wins, and the update waits for Standby, as before T-35. The exception is the Standby that the module's
  disconnect path sets after a link loss during the install (`StartupModeHold::linkLost()`): it keeps the held mode (T-58;
  before, every Standby kept it, so the owner's Standby in the web UI was undone when the check ended);
- a link loss that the update did not cause (`controller:bluetooth:disconnect` outside the install phase), a controller
  error and an autotune start. Before T-35 each of them left the machine in Standby after the startup mode had been applied.
  From `ACTIVATE` or `BEGIN` until an application answers, the link drops on the controller's resets, and those drops keep
  the held mode. If one of these, or the owner's Standby, comes between `loop()` taking the held mode and the switch to it,
  `loop()` sees it in `StartupModeHold::cancels()` and goes back to Standby (T-58).

With a protocol mismatch nothing changes for the controller: the module drives nothing (`updateControl()` returns early),
`machineIdle()` counts the machine as idle, as before, and the startup mode waits the same way. Standby itself is never held:
a startup mode of Standby is applied at once, as before. Each hold, release and drop is a
`[module] controller update: ...` line in the controller log. Untouched: the boiler fill at start (`BoilerFillPlugin`, on
`controller:ready`) still starts its pump process at once; the check waits until it ends, a few seconds, since the pump is not
idle.

**The rejection note counts every crash.** `gm_uart_ota::failedTrials()` in `UartOtaSlots.h`: for an image rejected after
crashing, the boot words' failures plus the crash that rejected it, which the bootloader writes as the rejected word; for one
that never confirmed, its boots. Both notes (`run()`, `followUp()`) use it. `test_uart_ota_slots` runs the bootloader's own
`decide()` through a crash loop (3) and through 10 unconfirmed boots (10).

**The follow-up no longer keeps a waiting bootloader in update mode** (T-37 (#129), 2026-12-09, L-197; module only,
behind `GM_CONTROLLER_SLOTS`). Every request on the OTA channel restarts the bootloader's 30 s give-up, `INFO` included
(`poll()` in `boot_update.cpp`). So the follow-up, which asks `INFO` every second until an application answers, kept a
bootloader that waits after a failure in update mode until its 5 minutes ended: about 5.5 minutes with the machine stopped
(outputs off) instead of 30 s. Such failures are a refused `ACTIVATE` (for example `REASON_NO_ACTIVATION_LEFT` once a slot's 8
activation pairs are used), a `BEGIN` with no answer or refused for its size, and a transfer cut short. The bootloader changes
only over the ST-Link (13.11), so the module stops holding it. `gm_uart_ota::followUpStep()` (`UartOtaSlots.h`) decides for
each `INFO` answer in the follow-up:

- from an application: ask again, as before;
- from the bootloader, the first time, while a slot is valid and not rejected: `ABORT`. The bootloader answers OK and resets
  100 ms later, and the next boot's `decide()` starts the newest valid slot, the one the give-up would have started;
- from the bootloader otherwise (no slot to start, or still waiting after the `ABORT`): no `INFO` for 40 s at a time. That is
  longer than the give-up, with room for the HSI fallback's 8 % (13.1), so the give-up runs if it can.

Why `ABORT` rather than only the silence: the stop ends within about a second instead of 30 s, and the module needs no
assumption about the bootloader's give-up time. The bootloader on the board (v2) already handles it as today's does
(`gm_boot_receiver_logic.h` is the same there), and it erases and writes nothing. It drops a transfer whose slot is invalid
from its first erase anyway, and after an install or an activation it changes nothing (`done_`). The silence stays as the
fallback, for a bootloader that did not get the `ABORT`. A bootloader with nothing to start gets no `ABORT`: it would only
reset into the same wait. The check at start does not use the step, because there a waiting bootloader, also one with no
valid slot, is what lets the module send at once (13.17); that path is unchanged.

Host tests: `test_uart_ota_slots` checks the step, and against the bootloader's own `decide()` for every slot state: every
wait that a reset would end by starting a slot gets the `ABORT`. `test_boot_receiver` runs the step against the bootloader's
real receiver: after a refused `ACTIVATE` the `ABORT` ends the wait with nothing erased and the old slot starts; after a cut
transfer the old slot starts; an `ABORT` after an install leaves the new slot in place; a bootloader with no valid slot gets
none. The BlackPill sim (`fork/sim-stm32/tests/followup.robot`, with `j1.py` in the module's place) shows the real bootloader still
waiting 40 s after a refused `ACTIVATE` with `INFO` every second, leaving at once on the `ABORT`, and leaving 30 s after a
single `INFO`. Not run on the machine. The switch back before a transfer (`revert()`) gets the same follow-up since T-79
(below).

**A refused update is tried again when it can succeed, and not at every start** (T-76 (#168), 2026-12-09, L-210;
module only, behind `GM_CONTROLLER_SLOTS`; found by the review of 2026-12-09). Two refusals used to end the check until the
module's next start, and neither changes the bootloader, the slot builds or the `INFO` layout.

- **Busy.** The application refuses `BEGIN` and `ACTIVATE` with `BAD_STATE`, `REASON_BUSY` while a pump, valve or heater
  setpoint is on. The module waits for Standby before it asks, but with a protocol mismatch it cannot see the machine and
  sends it nothing (`machineIdle()` counts it as idle). After a web UI update in Brew to a module with another protocol, the
  controller kept the old module's brew setpoint, refused at once, and was idle 20 s later after its link-loss stop, with
  nobody asking again: the machine showed "Version mismatch" until a power cycle. Now the module plans and asks again 5,
  10, 20, 30, 30 and 30 s after each refusal (`gm_uart_ota::busyRetryDelayMs()`), about two minutes, which covers the stop
  (21 to 21.25 s after the last ping or the link coming up, up to 23 s on the HSI fallback's slow clock) by four tries, and
  then gives up until the next start. Each try goes through `nextPlan()` again, so it waits for Standby wherever the module
  can see the machine, and never reaches a process that runs; the check's phase goes back to "checking", so a held startup
  mode waits only up to its 60 s limit. Before each try the module waits for J1 to be up, since the stop mutes the link for
  2 s. Only the application answers `REASON_BUSY`: the bootloader's `REASON_TRANSFER_RUNNING` to `ACTIVATE` has the same
  value, so `gm_uart_ota::refusalOf()` counts a refusal as busy only when the `INFO` before came from the application, and a
  bootloader reached through the application's reset has no transfer to refuse for.
- **No activation left.** Each switch back to a build still in the other slot writes one of that slot's 8 activation pairs,
  which come back only when the slot is written again. The ninth was refused with `REASON_NO_ACTIVATION_LEFT`, and the
  module asked again at every start: at every power-on the controller reset into its bootloader, was refused, and came back
  on the old build (about a second since T-37). Now, on that refusal, the bootloader still waits (the receiver does not
  leave on it), and the module sends the build into the same slot at once: the transfer erases and rewrites the slot's
  header, which frees all 8 pairs, and the new copy starts on trial, as any install. Not when the other slot runs a trial:
  then the spent slot holds the only confirmed build, which bootloader v3 refuses to erase and v2 would erase
  (`gm_uart_ota::activateStep()`, checked against `gm_slots::lastConfirmed()` for every slot state). The module keeps the
  spent slot in its preferences (namespace `ctrlslots`: the slot, its sequence number and its MD5 as `INFO` reported them,
  and whether the transfer failed; `SpentSlot`). While `INFO` shows that slot unchanged, a later start does not send the
  `ACTIVATE` that would be refused: it sends the build if the other slot holds a confirmed build, does nothing while the
  other slot runs a trial (once the trial has confirmed itself, a later start sends), and does nothing at all once that
  transfer failed with the slot left as it was, until the module carries another controller build. The record is
  forgotten when the slot is written (an install gives it a new, higher sequence number; no activation can change a spent
  slot's) or the module carries another build for it. A transfer that fails after its first chunk has erased the slot, so
  the next start plans an ordinary transfer, which is retried at each start as before.

Host tests: `test_uart_ota_slots` checks the refusal's classification, the retry schedule and that it covers the link-loss
stop, the record, and the step, also against `gm_slots::lastConfirmed()` for every slot state in which the plan is
`ACTIVATE`. `test_boot_receiver` runs the fallback against the bootloader's real receiver: the refused `ACTIVATE` leaves it
waiting, the transfer of the same build into the same slot is taken without a reset, all 8 pairs are free afterwards, the
next start forgets the record, and once the copy has confirmed itself an `ACTIVATE` is taken again; with the other slot on
trial the module sends nothing, and the receiver would refuse the `BEGIN`. The BlackPill sim (`fork/sim-stm32/tests/refusals.robot`,
`j1.py` in the module's place) shows the real controller refusing `BEGIN` as busy while it heats with no pings, and taking
the module's fourth try after its link-loss stop, and the real bootloader still waiting after a `REASON_NO_ACTIVATION_LEFT`
refusal and taking a `BEGIN` at once. The sim has only the slot A image, so the fallback into the same slot is checked only
on the receiver. Not run on the machine.

**A refused switch back is followed up too** (T-79 (#170), 2026-12-09, L-T79-1; module only, behind
`GM_CONTROLLER_SLOTS`). When the current build runs on trial and the free slot holds the only confirmed build, the module
first switches back to it with `ACTIVATE` (13.9 step 4). If that failed other than as busy, the check ended with no
follow-up. A refusal (`REASON_NO_ACTIVATION_LEFT`, for example) comes from the bootloader that the application reset into,
and the bootloader does not leave on it, so the machine stood stopped for the bootloader's 30 s, and every later start did
the same until the trial had confirmed itself or used its boots. Now every way out of the switch back other than success
or busy runs the follow-up on the trial's slot (`gm_uart_ota::followUpSlot()`): its `ABORT` starts the trial again at
once, and it watches the trial until it confirms itself, which lets the next start send. The refused slot is not kept as
a `SpentSlot`: that record holds only the module's own build for the slot (`keepSpent()`), and this slot holds another one;
each later start costs the idle controller a restart of a few seconds instead. Host tests: `test_uart_ota_slots` checks
the follow-up's slot for each plan and the whole case on the module's helpers; `test_boot_receiver` runs it against the
bootloader's real receiver: the refused `ACTIVATE` leaves it waiting, the follow-up's step is `ABORT`, nothing is erased or
written, and the reset starts the trial, the slot the follow-up watches. Not run in the BlackPill sim (the module's side is
not in it; `followup.robot` already shows the real bootloader leaving at once on an `ABORT` after a refused `ACTIVATE`) or
on the machine.
