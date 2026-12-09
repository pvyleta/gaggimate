# SQ-03: Controller log and console over Wi-Fi

| | |
|---|---|
| Status | stages 1 and 2 done (2026-12-07): the controller log is read over Wi-Fi on the owner's machine; stage 3 waits for Q2 |
| Opened | 2026-12-07 |
| Owner at the machine | stage 2 (flash both boards once, then nothing to plug in) |
| Touches | controller firmware (`controller-stm32-blackpill`) and module firmware (`display-headless-n16r8`), both behind `-DGM_REMOTE_LOG`; bench tools; no web UI change |

## 1. The question

Owner, 2026-12-07: "whenever you tell me to connect over usb to check something, i would like this to be done
wirelessly." They asked whether a USB cable from the BlackPill's USB-C to the module's second (native) USB port would
do it. Today the controller's log and its serial commands (`S`) exist only on the BlackPill's USB-C, so every check
needs a PC cable at the machine.

## 2. What we know (2026-12-07)

### 2.1 Why not a USB cable between the boards

- The module's second port is the ESP32-S3's own USB. To read the BlackPill's USB log it would have to be a USB host,
  for which Arduino-ESP32 has no ready serial class (ESP-IDF's `usb_host` plus the CDC-ACM host driver would be
  needed). DERIVED (Arduino-ESP32 and ESP-IDF docs as remembered).
- Both boards are powered from the Gaggiuino PCB; a USB cable also joins their 5 V lines. DERIVED.
- It would not flash the BlackPill: the STM32 ROM USB bootloader starts only with BOOT0 held at reset (HANDOVER
  glossary, "DFU"). VERIFIED (doc).

### 2.2 What J1 already gives

- J1 is a full-duplex serial link between exactly these two boards, at `gm_uart::DEFAULT_BAUD` = 460800
  (`lib/NanoPbComm/src/uart/UartFraming.h:14`), with a documented 115200 fallback (T-19). VERIFIED (code).
- Every frame starts with a channel byte: 0 = protocol, 1 = controller firmware update
  (`lib/NanoPbComm/src/uart/UartTransport.h:18-21`). A frame for a channel the receiver does not know is dropped with a
  warning (`UartTransport.cpp`, `handleFrame`). VERIFIED (code).
- The controller's pump task (priority 1) runs `UartTransport::loop()` every 15 ms (`GaggiMateServer.cpp:62,89-97`).
  VERIFIED (code).
- The controller's USART2 transmit buffer is 1024 B (`-DSERIAL_TX_BUFFER_SIZE=1024`), and the STM32 core's
  `Uart::write()` spins while that buffer is full (`framework-arduinoststm32/cores/arduino/Serial.cpp:611-615`), so a
  sender that must never wait has to check `availableForWrite()` first. VERIFIED (code).

### 2.3 Where the log goes today

- Every `ESP_LOGx` on the BlackPill is `gm_log()`, which returns at once unless a USB host holds DTR, and otherwise
  writes only if the whole line fits the USB queue (`ports/stm32/stm32_compat/src/esp_compat.cpp`, T-17). VERIFIED
  (code).
- The diagnostics (T-06) and the post-mortem report (T-15) write through `gm_usb_try_write()` directly and run only
  while DTR is held (`src/controller/stm32_diag.cpp`, `src/controller/stm32_postmortem.cpp`). VERIFIED (code).
- The serial commands come from `Serial.available()` in `GaggiMateController::loop()`; only `S` exists
  (`GaggiMateController.cpp`, `handleSerialCommand`). VERIFIED (code).
- The module is an ESP32-S3 N16R8 with 8 MB of PSRAM (HANDOVER glossary) and serves its API from
  `WebUIPlugin::setupServer` with no authentication. VERIFIED (code).

## 3. The idea

A third J1 channel carries the controller's log to the module and the owner's commands back. The module keeps the last
32 KB of controller log and serves it on `gaggimate.local`. Nothing is rewired; both boards are flashed once the usual way.

### 3.1 Wire format: channel 2 (`UartTransport::CHANNEL_LOG`)

The first payload byte is the message type (`lib/NanoPbComm/src/uart/UartLog.h`):

| Type | Direction | Payload after the type byte |
|---|---|---|
| `SUBSCRIBE` (1) | module to controller | none: "send me your log". Sent when the link comes up and every 10 s after. |
| `TEXT` (2) | controller to module | sequence (u16 LE), lines lost on the controller since boot (u32 LE), then whole log lines ending in CR LF, at most 240 B of text |
| `CONSOLE` (3) | module to controller | up to 32 characters for the serial command handler (`S`, ...) |

The controller sends `TEXT` only while subscribed, so a module without this feature never receives it. A controller
without it logs one "unknown channel" warning per `SUBSCRIBE`, every 10 s, on its own USB log only.

### 3.2 Controller side

- `gm_log`, the diagnostics and the post-mortem report put each finished line into a 4 KB ring of whole lines as well
  as on USB (`gm_remote_log_append()`). It runs from any task or interrupt inside the same BASEPRI critical section
  that `gm_usb_try_write()` uses; when the ring is full the oldest whole lines make room and are counted as lost.
  The ring fills from boot, so the boot lines are there when the module subscribes.
- The server's pump task sends the ring: at most one `TEXT` frame per 50 ms (at most 4.8 KB/s, about a tenth of the
  link at 460800), and only if USART2's transmit buffer has room for the whole encoded frame, so the pump task never
  waits on a log frame. Log lines therefore never delay a control task, and protocol frames wait at most one log frame
  (about 5 ms at 460800, 21 ms at 115200).
- The subscription ends when the link drops; the module renews it.
- `CONSOLE` characters go into a 32-character queue that the loop task reads next to `Serial`, so `S` behaves as if
  typed on USB (its T-18 pacing applies to USB only; the ring takes the whole dump).
- The diagnostics run while a USB host holds DTR or the module is subscribed. The post-mortem report is sent to the
  ring each time a subscription starts, as it is to USB each time a terminal opens.

### 3.3 Module side

- The channel 2 handler (on the client's pump task) appends `TEXT` to a 32 KB text ring in PSRAM (8 KB internal if
  there is none). The module adds its own lines, starting `[module]`, for link up and down, lost `TEXT` frames (a gap
  in the sequence) and lines the controller reports lost.
- `GET /api/controller/log` returns the last 16 KB as plain text. `?since=N` returns the text from byte N on (at most
  16 KB); the headers `X-Log-Start` and `X-Log-Next` give the first byte returned and where to continue, so a reader
  polls with `since=<X-Log-Next>` and sees a gap if `X-Log-Start` is past its `since`.
- `POST /api/controller/console` with form field `cmd` sends the characters (503 while the link is down).
- `scripts/bench/remote_log.py <logfile> [host]` does over Wi-Fi what `stm32_log.py` does over USB: appends the log
  with the PC's time and sends whatever is written to `<logfile>.cmd`.

## 4. Stages

### Stage 0: Design

- **Needs:** nothing at the machine.
- **Do:** this file.
- **Done when:** written (2026-12-07; the owner asked to start stage 1 straight away).

### Stage 1: Firmware on both boards and the bench reader (T-25)

- **Needs:** stage 0.
- **Do:** section 3, behind `-DGM_REMOTE_LOG` in `env:controller-stm32-blackpill` and `env:display-headless-n16r8`;
  host tests for the controller's line ring, the wire format and the module's text ring; the bench reader; docs.
- **Done when:** all builds pass, the host tests pass and catch mutations, the stock `controller`, `display` and
  `display-headless-8m` builds are unchanged.

### Stage 2: Bench

- **Needs:** stage 1; owner flashes the BlackPill over the ST-Link and the module over COM3 (mains unplugged), then
  unplugs the BlackPill's USB-C.
- **Do:** read the controller log over Wi-Fi from a cold boot (boot lines and post-mortem present); send `S` and see
  the whole dump; let the diagnostics run for 10 minutes and check for no `Dropped ... invalid frames` on either side
  and no `lost` lines; reset the controller (ST-Link or power) and see the module mark the link drop and the new boot.
- **Done when:** all of that holds, and HANDOVER and the bench README say that log reading no longer needs the USB-C.

### Stage 3 (optional): The module's own log

- **Needs:** stage 2, owner's yes (Q2).
- **Do:** copy the module's own log (now on COM3) into a second ring at `/api/module/log`.
- **Done when:** a module boot log can be read over Wi-Fi.

## 5. Risks and limits

- **Control timing.** The log path must never block a control task. The ring append is a bounded copy (at most
  194 B) in a critical section, like the USB write since T-17; the frame send is on the pump task and checks room
  first. Formatting now happens with no USB host too: a `%f` line costs tens of microseconds, at the existing log rate.
- **The link it diagnoses.** If J1 is down or the module is off, there is no Wi-Fi log; the BlackPill's USB-C stays the
  fallback and keeps working as before.
- **Bandwidth at 115200.** If the link ever has to drop to 115200 (T-19), the log can take up to about 40 % of it.
  Q3.
- **No authentication.** Anyone on the Wi-Fi can read the log and send `S`, as anyone can already run the machine from
  the web UI. Q1.
- **Flashing still needs cables.** The BlackPill until SQ-02, the module always: there are no fork releases (D-14).

## 6. Open questions

1. Q1: keep the console endpoint (unauthenticated, like the rest of the API), or read-only log? Owner. Default: keep,
   only `S` exists.
2. Q2: the module's own log too (stage 3)? Owner.
3. Q3: at 115200, lower the log rate cap? Agent, at stage 2 if the fallback is ever needed.

## 7. Log

- 2026-12-07: written at the owner's request after comparing a USB cable between the boards with a J1 channel (section
  2.1); the owner said to start straight away, so stage 1 begins as T-25.
- 2026-12-07: stage 1 done (T-25), built, not run on hardware. Both firmwares, the host test `test_remote_log` (22 pass,
  15 mutations caught) and `scripts/bench/remote_log.py` (checked against a local stand-in for the module). Sizes: STM32
  +1,112 B flash, +4,392 B RAM; module +3,836 B flash, +56 B RAM and 32 KB of PSRAM; the stock `controller`, `display`
  and `display-headless-8m` builds unchanged (LEDGER
  L-161). Next: stage 2 at the machine.
- 2026-12-07: stage 2 done on the owner's machine (LEDGER L-167). Both boards flashed at `86e934a`, mains unplugged.
  Off mains: the boot lines from the first one on, the boot report, `S` through the console (whole dump), diagnostics
  every 10 s with `drop=0 ldrop=0`, and a controller reset over the ST-Link (`[module] link down`, `link up` 4 s later,
  the new boot complete). On mains with no cable at the machine for about 10 minutes, autotune and a heat-up included: no
  lost lines, no missing frames, no `Dropped ... invalid frames` on the controller side. The module's own log (COM3) was
  not read, so its side of the frame check is not recorded. `remote_log.py` kept reading across a module power cycle.
  Log reading no longer needs the BlackPill's USB-C while J1 is up. Stage 3 waits for Q2.
