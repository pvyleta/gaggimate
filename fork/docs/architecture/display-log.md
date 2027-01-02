# The display's own log

The module and the wide display keep their own log (`ESP_LOGE`, `ESP_LOGW` and `ESP_LOGI`), so that a fault can be read
after it happened, without a special build ([#615](https://github.com/pvyleta/gaggimate/issues/615)). The controller's log is
another one: [remote-log.md](remote-log.md).

Status: read over Wi-Fi on the owner's machine on 2026-12-31 (BENCH, [#615](https://github.com/pvyleta/gaggimate/issues/615)). Not yet
seen on a display: the machine's readings (section 1.1), reading over USB, and the text kept after a crash (UNVERIFIED).

## 1. What is kept

| Where | Size | Survives |
|---|---|---|
| PSRAM | the newest 512 KB, the saved log read back at the start included | nothing |
| Flash, `/log.txt` and `/log-old.txt` on LittleFS | up to 320 KB: a file is replaced once it holds 128 KB, and one save adds up to 32 KB | a restart, a crash, a power-off, an update over Wi-Fi |
| RTC memory: what is not in flash yet | 6 KB | a restart, a crash, a watchdog |

A power-off loses at most what was logged since the last save, about a minute, and longer while the pump runs, during an update or
while the screen is used. The flash holds about a day of Standby or 5 hours of a machine that is on, whichever adds up first; a
minute of a shot or of Steam counts like 6 of waiting (DERIVED: 6, 25 and 160 KB an hour).

- **Passwords.** What follows `password:` or `password=` in a line is replaced by `***`, before the line is kept. The USB port still
  prints the access point's password, for a headless module's first set-up.
- **Network names and addresses stay in the log.** Do not copy them into the repository or an issue.
- **Not kept:** lines from interrupts and critical sections, the ROM's and the crash handler's output (a crash shows as `Last
  restart: reset=panic`, with the core dump's task, program counter and cause), and what a line has beyond 319 characters.

### 1.1 The machine's readings

The controller's own log has more detail, but only the display's memory holds it, for about an hour. These lines are in the display's
log (`fork/display/MachineLog.h`, [#669](https://github.com/pvyleta/gaggimate/issues/669)):

- **Readings:** `Brew on, 1 s, target 93.0 (99.0), C/heater/bar/pump/ml/s: 93.1/45/9.01/62/2.31 ...`. The mode, ` on` while a
  shot, a flush, steam or water runs, the time between two readings, the target as shown and as sent to the controller (with the
  Temperature Offset and the group's warm-up), then up to six readings, the newest last: the temperature as shown, the heater
  power asked for in %, the pressure, the pump's power in % and its flow. A new target starts a new line. Every second while
  something runs and for a minute after, every 10 s while the machine is on, once a minute in Standby. The heater power is what
  the controller asks for, not what reaches the heater.
- **A shot, a flush or a cooling:** `Brew starts: profile ..., heater gains ..., pump ..., offset ... C` and `Brew ends: 52.4 ml
  pumped`. With the readings, the gains split the heater's power into its PID and feed-forward parts (`Heater::loopPid()`).
- **Steam:** `Steam wand open` and `Steam wand shut after 42 s: ..., 11.4 ml put back` mark the turns of the knob as the refill
  reads them ([ADR 58](../adr/0058-the-steam-pump-puts-back-what-leaves-while-the-wand-is-open.md)).
- **The controller:** `Controller: [ms][W][tag] ...` for its warnings and errors, the same one once a minute (it remembers the
  last eight), and `Controller link up` or `down`.
- **The display:** two lines with the time, the mode, the Wi-Fi (signal now, and its range since the last such line), the free
  memory, the longest pass of the main loop and the chip's temperature. When the mode or the Wi-Fi changes, every minute without
  the home Wi-Fi, else every 5 minutes, and every 10 in Standby.

## 2. Reading it

- **Over Wi-Fi**, the home Wi-Fi or the display's own: `python fork/scripts/bench/gm.py log --display --all`, or in a browser
  `http://gaggimate.local/api/display/log` (`http://4.4.4.1/api/display/log` on its own network) for the newest 16 KB. `?since=N`
  and the `X-Log-Start` and `X-Log-Next` headers work as in [remote-log.md 3.1](remote-log.md). Anyone on the network can
  read it, as they can the settings.
- **Over USB**, when the Wi-Fi does not work: `python fork/scripts/bench/display_log_usb.py <port> <file>`, with the machine
  unplugged at the wall. It sends the line `SHOWLOG`, and the log comes at about 10 KB/s. Meanwhile the display keeps its new lines
  but does not print them.

Each start begins with `======== Start, version ... ========`. The number in front of a line is milliseconds since that start; the
line with the date ties it to the clock.

## 3. How it works

`fork/display/DisplayLog.cpp`, a display plugin, built with `-DGM_DISPLAY_LOG` (`[j1_display]` in `fork/platformio.ini`). Its parts
without hardware are in `DisplayLogText.h`.

- **Getting the lines.** In code that the Arduino core compiles, `ESP_LOGx` calls `log_printf()`, which `esp_log_set_vprintf()` does
  not see. The core already links `log_printf()` to a wrapper in Espressif's `libesp_diagnostics`, so the fork wraps the function that
  one calls: `-Wl,--wrap=log_printfv`. ESP-IDF's own libraries, built to log errors only, come through `esp_log_set_vprintf()`.
- **Saving.** Once a minute, or after 30 s with 4 KB waiting, in a short task on core 1. A flash erase stops both cores for some
  tens of milliseconds and can lose a message from the controller ([#660](https://github.com/pvyleta/gaggimate/issues/660)), so no save starts
  while the pump runs or during an update, nor within 5 s of a touch unless 5 minutes have passed.
  A save writes 32 KB at most.
  It also waits for a pause in the controller's log, 1 to 5 s after its last text: the controller reports every 10 s, and after a
  cold start both boards count from the same moment, so a save on the minute met the report again and again (DERIVED,
  [#702](https://github.com/pvyleta/gaggimate/issues/702)).
- **The serial port's task.** A lost message makes the Arduino core's `uart_event_task` log a warning through all of the above. Its
  2048 B stack overflowed there once and restarted the display; `[j1_display]` gives it 4096 B
  ([lab notebook, 2027-01-02](../lab-notebook/2027-01-02.md)).
- **Wear.** A save erases about two of the file system's 864 blocks, and LittleFS spreads them. At one save a minute and half of the
  blocks free, a block is erased about 7 times a day; flash is specified for 100,000 (DERIVED).
- **Why not PSRAM alone.** With the display's Wi-Fi gone, USB is the way to the log, and connecting USB means switching the machine
  off.

## 4. Tests

`test/fork/test_display_log` (host): the masking, the text kept over a restart, when it saves, the USB command,
the machine's readings and the controller's warnings. Simulator:
`DisplayLogTests`, and `boot_wifi_never.py`, which checks that the access point's password is in neither the served nor the saved log
and that the log of the run before is there. The simulator has no RTC memory, no flash timing and no USB command.
