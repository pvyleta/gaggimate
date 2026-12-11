# The controller's log and console over J1

The BlackPill's log and its serial console reach the module over the J1 link, and the module serves them on Wi-Fi, so
reading the controller needs no cable at the machine while J1 is up. This doc says which builds have it, how a log line
travels, what the module serves at `/api/controller/log` and `/api/controller/console`, and the limits. It is for anyone
reading the controller's log or changing the code that carries it. The design and its stages are in
[SQ-03](https://github.com/pvyleta/gaggimate/issues/88); the build was
[T-25](https://github.com/pvyleta/gaggimate/issues/117).

## 1. What it is and which builds have it

The controller logs to the BlackPill's USB-C port (USB CDC). With `-DGM_REMOTE_LOG` every finished log line also goes into
a ring on the BlackPill, from which it is sent over J1 on a channel of its own (`UartTransport::CHANNEL_LOG`, channel 2;
[overview.md](overview.md) section 3 lists the channels). The module keeps the last 32 KB of it, serves it at
`GET /api/controller/log`, and passes the characters posted to `POST /api/controller/console` back to the controller's
serial command handler, as if typed on the USB port. The USB log is unchanged and stays the fallback.

`GM_REMOTE_LOG` is set in two envs in `fork/platformio.ini`, and both ends need it:

- `env:controller-stm32-blackpill`, and through it the slot builds `env:controller-stm32-blackpill-a` and `-b` that the
  module carries and installs.
- `env:display-headless-n16r8`.

The stock envs (`controller`, `display`, `display-headless-8m`) are built without it. The display simulator
(`env:display-sim`) sets it and runs the module's side against a stand-in controller on a simulated J1
(`sim/comms/SimJ1.h`); the J1 timing and the real controller's side still need the machine. The BlackPill simulator reads the controller's log by a
hook on `gm_remote_log_append()`, which every line passes through ([fork/sim-stm32/README.md](../../sim-stm32/README.md)).

The two ends stay compatible when only one has the flag. The controller sends log text only after the module has asked
for it, so a module without the flag never receives any. A controller without the flag drops each request with one
"Dropping frame for unknown channel 2" warning on its own USB log, every 10 s (`UartTransport::handleFrame()` drops any
frame for a channel the receiver was built without).

Status: BENCH. The log has been read over Wi-Fi on the owner's machine, off mains and on mains, since 2026-12-07 (L-167),
and the bench tools use it routinely.

J1 carries it, rather than a USB cable from the BlackPill to the module's native USB port, because that would need the
ESP32-S3 to act as a USB host, would join the two boards' 5 V lines, and still could not flash the BlackPill (its ROM USB
bootloader needs BOOT0 held at reset) (DERIVED; SQ-03, #88).

## 2. How a log line travels

### 2.1 On the controller

`fork/stm32/lib/runtime/src/gm_remote_log.cpp` holds the controller's side, `gm_remote_log_logic.h` the ring. Two rules
keep it out of the control loops' way: putting a line in never waits, and sending never waits.

**Putting lines in.** `gm_log` (`gm_usb_log.cpp`, behind every `ESP_LOGx` on the BlackPill), the diagnostics' `write()`
(`gm_diag.cpp`) and the post-mortem reporter (`gm_postmortem.cpp`) hand each finished line, with its CR LF, to
`gm_remote_log_append()`. It copies the line, at most 194 bytes (192 of text and CR LF), into a 4 KB ring of whole lines
(`gm_remote_log::LineRing<4096>`) under BASEPRI (`taskENTER_CRITICAL_FROM_ISR()`), the same kind of critical section as
`gm_usb_try_write()`. It may be called from any task or interrupt, before or after the scheduler starts. A full ring drops
its oldest whole lines to make room and counts them as lost; it never refuses a line or waits. The ring fills from boot,
whether or not the module has subscribed yet, so the boot lines are kept for it.

With `GM_REMOTE_LOG`, `gm_log` formats every line whether or not a USB terminal has the port open, so that the ring holds
them; without it, a line with no terminal open is not formatted at all. Formatting a line with a `%f` costs tens of
microseconds (DERIVED), at the rate the code already logs.

**Sending.** `gm_remote_log_attach()`, called from `GaggiMateController::setup()` after `enableUart()` and before
`init()`, hooks a send step onto the server's pump task (`GaggiMateServer::pumpTask`, priority 1, woken by received bytes
or every 15 ms). The step runs after the protocol's own sends in each pass, so a log frame never goes ahead of them. It
sends one `TEXT` frame only when all of these hold:

- the link is up and the module has subscribed (a link drop ends the subscription; the module renews it);
- at least 50 ms have passed since the last `TEXT` frame (`TEXT_INTERVAL_MS`);
- USART2's transmit buffer (1,024 B, `-DSERIAL_TX_BUFFER_SIZE=1024`) has room for the whole encoded frame, checked with
  `Serial2.availableForWrite()`. The largest frame is 252 B on the wire (DERIVED from the constants: 7 B header and 240 B of text,
  the channel byte and CRC, COBS overhead and the delimiter; a `static_assert` keeps it below the buffer size). The STM32
  core's `Uart::write()` spins while its buffer is full (`while (!availableForWrite())` in the core's `Serial.cpp`,
  VERIFIED), so this check is what keeps the pump task from waiting.

A frame takes whole lines from the front of the ring, up to 240 B of text; a line longer than that goes in pieces.

**Diagnostics and the post-mortem.** The diagnostics task reports while a USB terminal has the port open or the module is
subscribed ([faults-and-watchdog.md](faults-and-watchdog.md)). The post-mortem report goes into the ring each time the
module subscribes, as it goes to USB each time a terminal opens the port; the record is marked seen the first time its
stop line goes to either.

**The console.** `CONSOLE` characters from the module go into a 32-character queue (a full queue drops the rest, as keys
typed faster than they are read would be). The loop task reads that queue in `GmControllerHooks::loopPass()`, after
`GaggiMateController::loop()` returns, and hands each character to `handleSerialCommand()`, so a command from Wi-Fi is
handled exactly like one typed on USB. The only command is `S`, the status dump. On USB the dump is held in a 2 KB
backlog and sent over the next loop passes (`gm_log_burst_*`); the ring takes the whole dump, up to about 1.4 KB, at
once.

### 2.2 The wire format

Channel 2's payload starts with a message type (`fork/lib/gm_j1/src/UartLog.h`); integers are little-endian.

| Message | Direction | Payload after the type byte |
|---|---|---|
| `SUBSCRIBE` (1) | module to controller | none: send me your log until the link drops |
| `TEXT` (2) | controller to module | sequence (u16), lines lost since boot (u32), then at most 240 B of whole lines ending in CR LF |
| `CONSOLE` (3) | module to controller | up to 32 characters for the serial command handler |

The sequence counts `TEXT` frames from 0 at each controller boot and wraps, so the module can see a frame go missing. The
module subscribes when the link comes up and again every 10 s (`SUBSCRIBE_INTERVAL_MS`), in case the controller restarted
without the link timing out. At one frame per 50 ms the log uses at most 4.8 KB/s, about a tenth of the link at 460800
baud.

### 2.3 On the module

`fork/display/ControllerLog.cpp` holds the module's side, a display plugin that `Controller::setup()` registers. It
attaches to the wired link at `controller:link:setup`, which `Controller::setupBluetooth()` raises after `enableUart()`. It keeps the text in a `LogTextRing` (`LogTextRing.h`) of 32 KB in PSRAM,
or 8 KB of internal RAM if no PSRAM is free. Every byte gets an offset counted from 0 at the module's boot, and the ring
keeps the newest bytes. The ring is in RAM, so a module restart empties it and the offsets start again.

On the client's pump task, `ControllerLog` follows the link: when it comes up it resets its frame tracker (the controller
may have restarted) and subscribes, and it renews the subscription every 10 s. Each `TEXT` frame is checked against the
previous one (`gm_uart_log::TextTracker`) and appended.

The module adds lines of its own to the stream, in the controller's format with the module's clock:
`[<ms>][I][module] <text>`. They are:

- at start, `controller log over J1, <n> bytes kept`, and why the module last restarted, with a core dump's size, task and
  program counter if one is in flash (`ModuleResetReport.h`; `gm.py coredump` downloads the dump);
- `link up` and `link down`;
- `<n> log frames from the controller missing` when the sequence has a gap, and `controller dropped <n> log lines (its
  ring was full)` when the controller's lost count goes up;
- `controller update: ...`, each step of an update of the BlackPill through the module (`ControllerSlots::note()`,
  [firmware-update.md](firmware-update.md)).

## 3. What the module serves

The plugin adds both endpoints to `WebUIPlugin`'s server (`webui:server:setup`), so they exist only with `GM_REMOTE_LOG`;
they are not part of the web UI.

### 3.1 `GET /api/controller/log[?since=N]`

Returns the controller's log as plain text, at most 16 KB per request. The headers say where the text sits in the stream:

| Header | Meaning |
|---|---|
| `X-Log-Start` | Offset of the first byte returned |
| `X-Log-Next` | Where to continue: the next request passes `since=<X-Log-Next>` |
| `X-Log-Link` | `up` or `down`: whether the module hears the controller on J1 now |

Without `since`, it returns the newest bytes, up to 16 KB, starting at a whole line. With `since`, it returns the text
from that offset on. If the bytes at `since` were already overwritten, or `since` lies past the end (a reader from before
a module restart), it starts at the oldest byte kept; a reader sees the jump because `X-Log-Start` differs from its
`since`. The reply is read from the ring piece by piece as it is sent; a byte overwritten meanwhile comes as `~`. It
answers 400 when `since` is not a number, and 503 when the module had no memory for the log or the ring stays busy.

### 3.2 `POST /api/controller/console`

Takes the form field `cmd` and sends its characters, at most 32, to the controller's serial command handler; the link's
pump task sends them, and tries again if the transport does not take them. It answers 202 `sent`, 400 when `cmd` is
missing or empty, and 503 `controller link down or busy` while J1 is down or earlier characters still wait. The controller's answer
appears in the log; `S` returns the status dump.

### 3.3 Tools

- `python fork/scripts/bench/gm.py log` prints the log (`--tail N`, `--since N`, `--follow`, `--seconds S`), and
  `gm.py console S` sends a command and prints the log that follows it
  ([fork/scripts/bench/README.md](../../scripts/bench/README.md)).
  Both report a missing `GM_REMOTE_LOG` build when the module answers 404.
- `python fork/scripts/bench/remote_log.py <logfile> [host]` keeps reading into a file, every 0.5 s with
  `since=<X-Log-Next>`, stamps each line with the PC's time, and notes gaps, module restarts and link changes. Characters
  written to `<logfile>.cmd` are posted to the console once and the file is deleted. It is the Wi-Fi twin of
  `stm32_log.py`, which reads the USB port.

## 4. Limits

- **Only while J1 is up.** With the link down, or the module off, there is no log on Wi-Fi; read the BlackPill's USB-C
  port instead. While the BlackPill runs its bootloader (during an update), nothing is sent on the log channel; the
  module's `controller update:` lines show the update's progress.
- **4 KB on the controller.** Lines logged while the module is not subscribed stay in the controller's ring until it fills;
  then the newest 4 KB are kept and the module reports the count of lines lost. The ring holds about 0.8 s of the fastest
  sending rate.
- **32 KB on the module,** lost when the module restarts.
- **Not the module's own log.** The module's ESP32 log stays on its USB-C port; only its `[module]` lines are in this
  stream. Serving the module's own log over Wi-Fi (SQ-03 stage 3, `/api/module/log`) is not built.
- **No authentication.** Anyone on the Wi-Fi network can read the log and send `S`, as anyone there can already run the
  machine from the web UI.
- **Memory.** On the BlackPill the feature costs about 1.1 KB of flash and 4.4 KB of static RAM, nearly all of the RAM
  the 4 KB ring. On the module it costs about 4 KB of flash and 32 KB of PSRAM; a log request is copied out of the ring
  piece by piece and allocates no reply buffer of its own. The build figures behind these, from 2026-12-07, are in the
  lab notebook (L-161).
- **Control timing.** The log path never waits on a control task's behalf: a line goes in with a bounded copy, and a frame
  goes out only when it fits. A protocol frame waits at most one log frame on the wire, about 5 ms at 460800 baud
  (DERIVED). The hazard log records this as [R-23](../safety/hazard-log.md#former-risk-entries).

## 5. Tests

`test/fork/test_remote_log` (host, `python -m platformio test -e native -f fork/test_remote_log`) covers the pure parts:
the controller's line ring (`gm_remote_log_logic.h`), the wire format and the module's frame tracker (`UartLog.h`), and
the module's text ring (`LogTextRing.h`). The send step, the endpoints and the timing on the wire are covered only by use
on the machine.
