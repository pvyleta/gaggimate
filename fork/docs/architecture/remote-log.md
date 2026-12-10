# The controller's log and console over J1

## 12. Log and serial console over J1 (SQ-03, T-25)

Built only with `-DGM_REMOTE_LOG`, set in `env:controller-stm32-blackpill` and `env:display-headless-n16r8` (no other env sees
it). The log still goes to USB CDC exactly as before; every line also goes to the module over J1, which serves it on Wi-Fi at
`/api/controller/log` and passes `/api/controller/console` back to the serial command handler. Design, wire format and stages:
[SQ-03](https://github.com/pvyleta/gaggimate/issues/88). Not run on hardware (stage 2).

**It must not slow the controller** (`fork/stm32/lib/runtime/src/gm_remote_log.cpp`):

- `gm_log`, the diagnostics' `write()` and the post-mortem reporter put each finished line into a 4 KB ring of whole lines
  (`gm_remote_log_append()`, `gm_remote_log_logic.h`): a copy of at most 194 bytes under BASEPRI, the same critical section as
  `gm_usb_try_write()`. A full ring drops its oldest whole lines and counts them; it never refuses or waits.
- `gm_log` now formats every line, USB host or not, so the ring holds the boot lines for the module: a `%f` line costs tens of
  microseconds (DERIVED), at the rate the code already logs.
- The server's pump task (priority 1) sends: at most one frame of up to 240 B of text per 50 ms, and only while the module is
  subscribed and USART2's transmit buffer (1024 B) has room for the whole encoded frame (253 B), checked with
  `availableForWrite()`. The core's `Uart::write()` spins while the buffer is full (`Serial.cpp:611-615` in the core), so this
  check is what keeps the pump task from waiting. Log frames go after the protocol's own sends in each pass.
- The diagnostics run while a terminal has the USB port open or the module is subscribed. The post-mortem report goes into the
  ring each time the module subscribes, as it goes to USB each time a terminal opens the port; the record is marked seen the
  first time its stop line goes to either.
- `CONSOLE` characters go into a 32-character queue that the loop task reads after `Serial` (`GaggiMateController::loop`), so a
  command from Wi-Fi is handled exactly like one typed on USB. The `S` dump's T-18 pacing is for USB; the ring takes the whole
  dump (about 1.4 KB) at once.

**Limits.** The log reaches the module only while J1 is up; with the link down, read the USB-C port as before. Lines logged while
no module is subscribed stay in the ring until it fills (about 4 KB, the newest kept). The ring's 4 KB and the frame buffers
cost 4,392 B of RAM.
