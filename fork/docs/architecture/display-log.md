# The display's own log

The module and the wide display keep their own log (`ESP_LOGE`, `ESP_LOGW` and `ESP_LOGI`), so that a fault can be read
after it happened, without a special build ([#615](https://github.com/pvyleta/gaggimate/issues/615)). The controller's log is
another one: [remote-log.md](remote-log.md).

Status: sim-tested and built; not yet run on a display (UNVERIFIED there).

## 1. What is kept

| Where | Size | Survives |
|---|---|---|
| PSRAM | the newest 256 KB, the saved log read back at the start included | nothing |
| Flash, `/log.txt` and `/log-old.txt` on LittleFS | up to 192 KB: a file is replaced once it holds 64 KB, and one save adds up to 32 KB | a restart, a crash, a power-off, an update over Wi-Fi |
| RTC memory: what is not in flash yet | 6 KB | a restart, a crash, a watchdog |

A power-off loses at most what was logged since the last save, about a minute, and longer during a shot, an update or while the
screen is used. Two lines a minute with the time, the Wi-Fi's state, channel and signal and the free memory take about 0.5 KB
(DERIVED), so the flash holds well over 10 minutes unless something floods the log.

- **Passwords.** What follows `password:` or `password=` in a line is replaced by `***`, before the line is kept. The USB port still
  prints the access point's password, for a headless module's first set-up.
- **Network names and addresses stay in the log.** Do not copy them into the repository or an issue.
- **Not kept:** lines from interrupts and critical sections, the ROM's and the crash handler's output (a crash shows as `Last
  restart: reset=panic`, with the core dump's task and program counter), and what a line has beyond 319 characters.

- **Steam:** in Steam one reading a second, five to a line: `Steam bar/C/heater %/pump ml/s: 4.13/150.9/46/0.40 ...`, the newest
  last. `Steam wand open` and `Steam wand shut after 42 s: ..., 11.4 ml put back` mark the turns of the knob as the refill reads
  them ([ADR 58](../adr/0058-the-steam-pump-puts-back-what-leaves-while-the-wand-is-open.md)). About 2 KB a minute (DERIVED).

## 2. Reading it

- **Over Wi-Fi**, the home Wi-Fi or the display's own: `python fork/scripts/bench/gm.py log --display --all`, or in a browser
  `http://gaggimate.local/api/display/log` (`http://4.4.4.1/api/display/log` on its own network) for the newest 16 KB. `?since=N`
  and the `X-Log-Start` and `X-Log-Next` headers work as in [remote-log.md 3.1](remote-log.md). Anyone on the network can
  read it, as they can the settings.
- **Over USB**, when the Wi-Fi does not work: `python fork/scripts/bench/display_log_usb.py <port> <file>`, with the machine
  unplugged at the wall. It sends the line `SHOWLOG`, and the log comes at about 10 KB/s. Meanwhile the display keeps its new lines
  but does not print them.

Each start begins with `======== Start, version ... ========`. The number in front of a line is milliseconds since that start; the
line with the date, once a minute, ties it to the clock.

## 3. How it works

`fork/display/DisplayLog.cpp`, a display plugin, built with `-DGM_DISPLAY_LOG` (`[j1_display]` in `fork/platformio.ini`). Its parts
without hardware are in `DisplayLogText.h`.

- **Getting the lines.** In code that the Arduino core compiles, `ESP_LOGx` calls `log_printf()`, which `esp_log_set_vprintf()` does
  not see. The core already links `log_printf()` to a wrapper in Espressif's `libesp_diagnostics`, so the fork wraps the function that
  one calls: `-Wl,--wrap=log_printfv`. ESP-IDF's own libraries, built to log errors only, come through `esp_log_set_vprintf()`.
- **Saving.** Once a minute, or after 30 s with 4 KB waiting, in a short task on core 1. A flash erase stops both cores for some
  tens of milliseconds, so no save starts during a shot or an update, nor within 5 s of a touch unless 5 minutes have passed.
  A save writes 32 KB at most.
- **Wear.** A save erases about two of the file system's 864 blocks, and LittleFS spreads them. At 1,440 saves a day and half of the
  blocks free, a block is erased about 7 times a day; flash is specified for 100,000 (DERIVED).
- **Why not PSRAM alone.** With the display's Wi-Fi gone, USB is the way to the log, and connecting USB means switching the machine
  off.

## 4. Tests

`test/fork/test_display_log` (host): the masking, the text kept over a restart, when it saves, the USB command. Simulator:
`DisplayLogTests`, and `boot_wifi_never.py`, which checks that the access point's password is in neither the served nor the saved log
and that the log of the run before is there. The simulator has no RTC memory, no flash timing and no USB command.
