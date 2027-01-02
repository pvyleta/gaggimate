# Architecture overview: two boards, one link

How the fork runs GaggiMate on a Gaggiuino PCB v3: which firmware runs on which board, how the two boards talk over the
J1 cable, and how each board is updated. Start here before reading the other architecture docs, which this page lists at
the end. It is written for anyone working on the fork's code, including agents starting cold.

## 1. GaggiMate and Gaggiuino

Both turn a single-boiler espresso machine with a vibratory pump, most often a Gaggia Classic, into a controlled one: a
PID holds the boiler temperature in place of the thermostats, a triac dims the pump against a pressure transducer so that
a shot can follow a pressure or flow profile, and a screen or a web UI runs the shots and keeps their history.

- **Gaggiuino** ([Zer0-bit/gaggiuino](https://github.com/Zer0-bit/gaggiuino), docs in `GAGGIUINO/gaggiuino.github.io`) is
  the older project. Its controller is one STM32, a socketed BlackPill on PCB v3 and soldered on later boards, which runs
  everything: temperature, pump, valve and profiles. A Nextion screen, or a headless ESP32 module serving a web UI, plugs
  into J1 (L-134). Its source is public up to the legacy branch (L-043); the current firmware is reportedly closed (L-044,
  UNVERIFIED). Kits and boards come from its official suppliers. Licence CC BY-NC 4.0.
- **GaggiMate** ([jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate), docs.gaggimate.eu) is a newer, open project
  with its own board and screen. It splits the work over two ESP32-S3 boards: the controller switches heater, pump and
  valve and holds the safety logic; the display (a touchscreen, or a headless module with no screen) holds the UI, Wi-Fi,
  profiles, shot history, MQTT and HomeKit, and talks to the controller over BLE or a UART (L-100, L-101, L-136). The
  controller does nothing on its own: it takes its setpoints from the display and stops every output when the display has
  been silent for 20 s (L-107). Licence CC BY-NC-SA 4.0.
- **This fork** runs GaggiMate on Gaggiuino's hardware, with no hardware change ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)):
  GaggiMate's controller, ported to the BlackPill already in the socket, and GaggiMate's headless display firmware on the
  owner's ESP32-S3 module on J1. The machine around them: [modded-classic.md](../hardware/modded-classic.md).

## 2. The two boards

GaggiMate is two firmwares: a controller that switches the heater, pump and valve and reads the sensors, and a display
firmware that holds the user interface. The fork runs the controller on the BlackPill already in the Gaggiuino board's
socket and the display firmware, without a screen, on an ESP32-S3 module wired to the board's J1 connector. Neither board
nor the cable between them changes; only the firmware does ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md),
[ADR 1](../adr/0001-target-board-the-socketed-blackpill-gaggiuino.md),
[ADR 10](../adr/0010-display-the-owner-generic-esp32-s3.md)).

```
  Gaggiuino PCB v3 (unchanged: triac pump drive, valve SSR, SSR outputs, zero-cross sense,
                    MAX31855 thermocouple, ADS1015 pressure ADC on I2C1, 5 V supply)
     |
     |  BlackPill STM32F411 in its socket (unchanged)
     |    bootloader + controller in slot A or slot B     env:stm32-bootloader,
     |                                                    env:controller-stm32-blackpill(-a|-b)
     |    heater, pump, valve, sensors, safety stops; log on the BlackPill's USB-C
     |
     |  J1, the existing 4-wire cable: 5 V, TX, RX, GND
     |  USART2 (PA2 TX, PA3 RX) <-> GPIO18 RX, GPIO17 TX; 460800 baud, COBS + CRC-16
     |  channels: 0 protocol, 1 controller update, 2 log and console (GM_REMOTE_LOG)
     v
  Generic ESP32-S3 N16R8 headless module (unchanged wiring; SD card breakout on GPIO10 to GPIO13)
       GaggiMate display firmware, headless              env:display-headless-n16r8
       Wi-Fi, web UI and API, profiles, shot history; carries the controller's builds; no screen
```

Both boards run GaggiMate on the owner's Gaggia Classic, on mains, in daily use (BENCH), with the
[wide touch display](../hardware/wide-display.md) in the module's place since 2026-12-26. [README.md](../README.md) says
which build they run.

Sources: the PlatformIO envs in `fork/platformio.ini` and the board config `GAGGIUINO_V3_STM32` in
`lib/GaggiMateController/src/ControllerConfig.h` (VERIFIED, code); the board's connectors and pin map in
[gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md); the module and its wiring in [module.md](../hardware/module.md)
(L-134) and L-135 ([lab notebook, 2026-12-05](../lab-notebook/2026-12-05.md)); GaggiMate's two firmwares, its UART link and
its headless display in [gaggimate.md](gaggimate.md) (L-100 to L-107, L-136); the STM32 build in
[stm32-port.md](stm32-port.md) (L-137).

## 3. What runs where

### 3.1 The BlackPill: the controller

The BlackPill runs upstream's controller code (`lib/GaggiMateController`, started from `fork/stm32/app/main.cpp`) on
FreeRTOS, through the STM32 port in `fork/stm32/lib/`: `compat` makes the ESP-IDF and Arduino-ESP32 calls the controller
uses work on the STM32, `runtime` adds the fork's start-up, fault and logging code, and `boot` holds the logic the
bootloader shares with the controller. The board config is `GAGGIUINO_V3_STM32`, chosen at build time (`-DGAGGIUINO_V3`)
instead of upstream's board detection, with the ADS1015 as the pressure ADC (`-DGM_ADC_ADS1015`). The STM32F411 has no
radio, so the build has no Bluetooth (`-DGM_NO_BLE`) and J1 is the only link to the module.
[stm32-port.md](stm32-port.md) describes the port.

The flash holds a bootloader (`env:stm32-bootloader`, the first 16 KB) and two slots for the controller, A and B
(`env:controller-stm32-blackpill-a` and `-b`). At every reset the bootloader switches the outputs off, picks a slot and
starts it; it also installs the updates that arrive over J1 ([firmware-update.md](firmware-update.md)).
`env:controller-stm32-blackpill` builds the controller without the bootloader, for a flash over the ST-Link that
overwrites both.

The controller's safety stops run on the BlackPill and do not depend on the module
([faults-and-watchdog.md](faults-and-watchdog.md), [hazard log](../safety/hazard-log.md)). Their limits are defined in
[faults-and-watchdog.md section 1](faults-and-watchdog.md#1-the-stops-at-a-glance).

- The boiler temperature cut-offs, which the code calls "thermal runaway" (`thermalRunawayShutdown()`): a reading above
  `MAX_SAFE_TEMP` or a thermocouple that fails too many of its recent reads (`Max31855Thermocouple`) stops the heater
  and the pump; until the thermocouple's first valid read, the heater stays off (`isErrorState()`). None of them sees a
  sensor that still reads part of the heat.
- The link-loss stop: no ping from the module for longer than `PING_TIMEOUT_SECONDS` turns the heater and pump off.
- The pump gate's zero-cross watchdog (T-71, `gm_zero_cross`): the triac gate goes low when the mains zero-cross edges stop.
- The task watchdog (`gm_task_watchdog`) and the fail-safe stop (`gm_failsafe_stop()`): a control task that stops running
  drives every output off and the chip resets. The fault traps and the CPU's fault handlers end in the same stop.
- The heater-rise check (T-77, #352: a heater at 80 % or more whose boiler reading does not rise within a window set from
  the autotune) is on, with its own error 65 (`-DGM_HEATER_RISE_GUARD` and `-DGM_HEATER_RISE_TRIP`;
  [ADR 43](../adr/0043-the-heater-rise-check-is-on.md)). The latch hold that came with it is in every STM32 build.

The weight a shot shows without a scale is the controller's estimate from the pump's flow (upstream's
`PressureController::virtualScale()`). Upstream starts counting when the estimated puck conductance settles, which is
when the pressure stops rising, and takes what went into the puck before that as lost. With
`-DGM_WEIGHT_COUNT_FROM_PRESSURE` (#603) the count starts in the first update at 0.8 bar or more with water going into
the puck. It fits two weighed shots that fill the group below 0.8 bar; a shot that is above 0.8 bar while the group
still fills reads too high ([L-T603-2](../lab-notebook/2026-12-31.md)).

The controller logs to the BlackPill's USB-C port (USB CDC) and, in builds with `GM_REMOTE_LOG`, also over J1 to the module
([remote-log.md](remote-log.md)). The same port takes the serial command `S` (a status dump).

### 3.2 The module: the display firmware, headless

The module runs upstream's display firmware (`src/display/`) with the headless driver
(`src/display/drivers/HeadlessDriver.h`): no screen, the web UI and its API on Wi-Fi at `gaggimate.local`, profiles, and
shot history, in LittleFS on the module's flash: the SD card breakout is wired but does not start
([module.md](../hardware/module.md)). Its env, `env:display-headless-n16r8`, sets the module's pins (UART on GPIO17 and GPIO18, the
SD card in 1-bit SD_MMC mode on GPIO10 to GPIO13) and adds the fork's features behind build flags:

| Flag | What it adds |
|---|---|
| `NIGHTLY_BUILD` | Weight targets from the controller's flow estimate, since the machine has no scale ([ADR 12](../adr/0012-weight-targets-without-a-scale-upstream.md)) |
| `GM_OTA_RELEASE_URL`, `GM_OTA_DISPLAY_FIRMWARE`, `GM_OTA_NO_CONTROLLER_UPDATE` | The web UI's update follows the fork's releases and downloads this module's image; upstream's controller download is off |
| `GM_OTA_INSTALL_TAG` | Installs a release named by its tag, pre-releases included, while idle in Standby (`gm.py update`) |
| `GM_OTA_START_GATE` | Refuses an update while a process or an autotune runs, and puts the machine in Standby first |
| `GM_OTA_CHECK_RETRY` | The first release check runs a few seconds after Wi-Fi connects, and one that found no release is retried after 30 s, backing off to 30 minutes |
| `GM_CONTROLLER_SLOTS` | Carries the two controller slot builds and brings the BlackPill to them over J1 at each start ([firmware-update.md](firmware-update.md)) |
| `GM_REMOTE_LOG` | Receives the controller's log over J1 and serves it on Wi-Fi ([remote-log.md](remote-log.md)) |
| `GM_DISPLAY_LOG` | Keeps the module's own log over a restart and a power-off, and serves it on Wi-Fi and USB ([display-log.md](display-log.md)) |
| `GM_SWITCH_RESYNC` | A latching brew or steam switch that is already on when the link comes up acts only after it has been off and on again |
| `GM_SCALED_TEMP_OFFSET` | The Temperature Offset fades from 0 at 25 °C to its full value at 95 °C, and stays full above it (steam); upstream applies it whole at every temperature |
| `GM_PROFILE_BOILER_STEP` | Until an autotune has measured the boiler, three machine profiles (Gaggia Classic, Classic Pro, DeLonghi Dedica) give the heater-rise check a 35 s window instead of 45 s ([ADR 44](../adr/0044-machine-profiles-bring-a-heater-rise-window.md)) |
| `GM_MODULE_ROLLBACK` | A new module image runs on trial and is kept only once it is on its network with its web server up; otherwise the previous image comes back ([ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md)) |
| `GM_AUTOTUNE_REST` | A PID autotune waits in Standby until heater and pump have been off for a minute, so that it measures the boiler from rest ([faults-and-watchdog.md](faults-and-watchdog.md) section 7.5) |
| `GM_PUMP_DUTY` | A cleaning or tool program with a phase over 2 minutes, such as cooling the boiler, runs the pump at 60 % power at most: the pump is rated for 2 minutes on, 1 minute off. For a pressure or flow target the cap is a flow limit from the pump's calibration |
| `GM_STEAM_REFILL` | In Steam the pump runs from the moment the wand's knob opens until it is shut, at the rate at which steam leaves; both are read from the pressure, the heater's duty and the temperature. Shut, it runs below the Steam Pump Cutoff setting as upstream; a cutoff of 0 stays "no limit" ([ADR 58](../adr/0058-the-steam-pump-puts-back-what-leaves-while-the-wand-is-open.md)) |

The module's own log goes to its USB-C port and, with `GM_DISPLAY_LOG`, into its memory and flash
([display-log.md](display-log.md)).

`env:display-wide-191` is the same firmware for the wide touch display that took the module's place on the owner's
machine: a screen, its own pins, and the same features (both envs take them from `[j1_display]` in `fork/platformio.ini`). Pins and wiring:
[wide-display.md](../hardware/wide-display.md).

The drinks store (`GM_DRINKS`: `DrinkStore.cpp` and `Drink*.h` in `fork/display/`) keeps a list of drinks for the wide
display's home screen, each a profile with a target weight, and answers `req:drinks:list`, `:save` and `:select` on the
WebSocket; the web UI's Drinks page edits it and shows only when the display answers. Only the wide display's envs set the
flag. Their screens are the drinks UI ([fork/ui-wide/drinks/](../../ui-wide/README.md)): code-drawn, over upstream's.
`fork/display/DrinksPlugin.cpp` runs what a drink does around its shot (grind first, steam after).

## 4. The J1 link

J1 is the board's 4-pin connector meant for the Nextion screen: 5 V, USART2 RX (PA3), USART2 TX (PA2) and ground
([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md)). The module's GPIO17 transmits to PA3 and GPIO18 receives from
PA2, and the module takes its 5 V from the board through the same cable (DERIVED).

Both ends run `UartTransport` (`lib/NanoPbComm/src/uart/`) at 460800 baud (`gm_uart::DEFAULT_BAUD`). Each frame is the
channel byte, the payload and a CRC-16/CCITT-FALSE, COBS-encoded and ended by a 0x00 byte (`UartFraming.h`). The link counts
as up while both ends hear each other: each sends keepalives (every 250 ms, every 50 ms while searching) that say whether
it hears the other, and the link drops after 1 s without a valid frame. The channels:

| Channel | Carries | Code |
|---|---|---|
| 0, protocol | GaggiMate's own messages (nanopb, `lib/NanoPbComm/proto/gaggimate.proto`): commands, sensor readings, pings | `GaggiMateServer` on the BlackPill, `GaggiMateClient` on the module |
| 1, update | A new controller image, sent by the module to the BlackPill | `UartOta*.h`, [firmware-update.md](firmware-update.md) |
| 2, log | The controller's log to the module and console characters back; only with `GM_REMOTE_LOG` on both ends | `UartLog.h`, [remote-log.md](remote-log.md) |

A frame for a channel the receiver does not know is dropped with a warning in the receiver's log.

## 5. Updates

- **The module** updates over Wi-Fi from the fork's GitHub releases: from the web UI, or by tag with
  `python fork/scripts/bench/gm.py update <tag>` ([ADR 17](../adr/0017-the-module-updates-over-wi-fi.md),
  [releasing.md](../runbooks/releasing.md)). It can also be flashed over its USB-C port.
- **The BlackPill** updates through the module. Each module build carries the controller's slot builds of its own commit.
  When the module starts, with the machine idle, and finds the controller running a different build, it sends its build
  over J1 into the slot that is not running, and the bootloader starts it on trial. A build that runs healthily with the
  module for a minute confirms itself; one that keeps crashing or never confirms is dropped, and the bootloader goes back to
  the other slot ([firmware-update.md](firmware-update.md)). The ST-Link on the BlackPill's SWD pins is for the bootloader
  and for recovery.

Flashing over a cable happens with the machine unplugged at the wall ([mains-test-rules.md](../safety/mains-test-rules.md)).

## 6. The architecture docs

- [stm32-port.md](stm32-port.md): GaggiMate's controller on the BlackPill: the shims, what is stubbed or not ported, and
  the run-time risks.
- [firmware-update.md](firmware-update.md): the bootloader, the two slots and updating the BlackPill through the module.
- [faults-and-watchdog.md](faults-and-watchdog.md): the diagnostics, the fault post-mortem, the fault traps, the task
  watchdog, the zero-cross watchdog and the heater-rise check.
- [remote-log.md](remote-log.md): the controller's log and serial console over J1, served on Wi-Fi by the module.
- [display-log.md](display-log.md): the display's own log, what survives a restart and a power-off, and how to read it.
- [gaggimate.md](gaggimate.md): GaggiMate as the fork found it, before the port.
