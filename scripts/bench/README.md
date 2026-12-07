# Bench tools

Small tools from the first bench sessions (T-12, T-13, T-20, 2026-12-06), for an agent on the owner's Windows PC with
the machine on the bench. Python needs `pyserial` (PlatformIO brings it). OpenOCD comes with PlatformIO as
`%USERPROFILE%\.platformio\packages\tool-openocd` after the first ST-Link upload.

| Tool | What it does |
|---|---|
| `stm32_log.py <log>` | Reads the controller's USB log (BlackPill USB-C, VID 0483 PID 5740) into a file, holds DTR so the controller logs, reopens after every reset or reflash, and sends whatever is written to `<log>.cmd` (`S` = status dump). Keep it running for the whole session. |
| `remote_log.py <log> [host]` | SQ-03: the same over Wi-Fi, through the module (`gaggimate.local` by default), with no cable: polls `/api/controller/log` and posts what is written to `<log>.cmd` to `/api/controller/console`. Lines starting `[module]` come from the module (link up and down, missing frames). Needs both boards built with `-DGM_REMOTE_LOG` (on the owner's machine since 2026-12-07, L-167); stdlib only. Keeps reading across a module restart. The first choice for log checks: no cable at the machine. If J1 or the module is down there is nothing to read: use `stm32_log.py`. |
| `esp_log.py <port> <log> [--no-reset]` | Reads the headless module's CH343 port (its log, `ESP_LOG` included, is on UART0 at 115200). Without `--no-reset` it reboots the module once so a first boot's Wi-Fi password is captured. |
| `esp_hold_reset.py <port> <s>` | Holds the module in reset for `<s>` seconds, then lets it boot: a link loss without touching J1. |
| `wait_log.py <log> <from_line> <regex> <timeout_s>` | Waits for a line in a log after a given line count, then prints what arrived. |
| `outputs_poll.tcl` | OpenOCD script: prints every change of the four load outputs (heater PA15, SSR2 PA8, pump PA1, valve PC13) over SWD for 45 s without halting the core; `-c "set RESET_FIRST 1"` restarts the controller first. |

Windows opens a COM port for one program at a time: stop a reader before flashing over that port or holding it in
reset, and send controller commands through `<log>.cmd`. The ST-Link is shared the same way: no two OpenOCD sessions
at once, and none during a PlatformIO upload.

Examples (Git Bash, repo root):

```bash
python -u scripts/bench/stm32_log.py "$TEMP/t14-controller.log" &      # controller log, keep running
python -u scripts/bench/remote_log.py "$TEMP/t14-controller.log" &      # or the same over Wi-Fi (SQ-03), no USB-C cable
printf S > "$TEMP/t14-controller.log.cmd"                             # status dump into that log
OCD="$USERPROFILE/.platformio/packages/tool-openocd"
"$OCD/bin/openocd.exe" -s "$OCD/openocd/scripts" -f interface/stlink.cfg -c "transport select swd" \
  -f target/stm32f4x.cfg -c "set RESET_FIRST 0" -f "$(cygpath -m scripts/bench/outputs_poll.tcl)"
```

Logs are working files: keep them outside the repo, and copy only the findings into LEDGER.md.
