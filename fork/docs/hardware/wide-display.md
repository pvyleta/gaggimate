# The wide touch display (LilyGo H681)

The LilyGo T-Display-S3 AMOLED 1.91" with touch, which has the headless module's place on J1
([ADR 47](../adr/0047-a-wide-touch-display-replaces-the-module.md)): its pins, wiring and power. On the owner's
machine since 2026-12-26 ([lab notebook](../lab-notebook/2026-12-31.md)); before that the machine ran
[the module](module.md).

## 1. What it is

An ESP32-S3R8 with 16 MB of flash and 8 MB of octal PSRAM, a 536 × 240 RM67162 AMOLED and a CST816 touch chip (VERIFIED,
LilyGo's README). The owner's board is the QSPI version: the panel, touch and buttons work with the demo build on a PC's
USB (BENCH, 2026-12-23, [#373](https://github.com/pvyleta/gaggimate/issues/373)).

## 2. Wiring to J1

Everything J1 needs is at one end of one pin row, on the side marked `10` to `16`:

| J1 pin on the board | Signal | Display pin | Role at the display |
|---|---|---|---|
| 1 | 5 V | `VSYS` (either one) | Power |
| 2 | UART2_RX (PA3) | `16` | TX |
| 3 | UART2_TX (PA2) | `15` | RX |
| 4 | GND | `G`, between `15` and `VSYS` | Ground |

- Go by the J1 pin, not the wire colour ([module.md](module.md) section 2).
- `VSYS` sits right next to `16`. Check for a solder bridge before power.
- **Never put 5 V on the other row.** The pin between `39` and `3.3V` there is the battery's on the touch board's
  schematic, although LilyGo's pinout picture (of the version without touch) calls it 3.3 V. Leave it unconnected.
- Do not use the board's two 4-pin sockets for J1. Their supply pin is 3.3 V, not 5 V, and their signals are taken: one has
  43 and 44, where the ESP32's boot messages would reach the BlackPill, the other the touch chip's 2 and 3 (VERIFIED,
  schematic).
- The SD card reader is not used: this build keeps profiles and shot history in the display's flash.

The board labels are from LilyGo's picture of the version without touch, the nets from the touch version's schematic
(V1.0, 2023-11-20) (VERIFIED in the documents). Wired this way, the owner's display runs on the
machine (BENCH). Before wiring J1, with the display on a PC's USB alone, measure about 5 V between `VSYS` and `G`.

## 3. Pins

| GPIO | Use |
|---|---|
| 5, 6, 7, 17, 18, 47, 48 | Panel (QSPI, CS, reset) |
| 9 | Panel tearing signal, unused by the firmware |
| 38 | Panel power, on when high |
| 2, 3, 21 | Touch: SCL, SDA, interrupt (unused by the firmware) |
| 4 | Battery voltage |
| 0 | BOOT button |
| 19, 20 | USB |
| 43, 44 | UART0: the ESP32's boot messages |
| **16, 15** | **J1: TX, RX** |
| 1, 10 to 14, 39 to 42, 45, 46 | Free; 45 and 46 are read at reset, so leave them alone |

The module's pins for J1, 17 and 18, belong to the panel here. Upstream's screens have the link on 43 and 44, but there the
ESP32's boot messages would reach the BlackPill. 15 and 16 go nowhere else on the schematic and sit next to 5 V and
ground (DERIVED). They are set in `fork/wide/WideDriver.cpp`.

## 4. Power

`VSYS` is the USB-C's 5 V line (`VBUS`), which feeds the board's own 3.3 V regulator through a diode (VERIFIED,
schematic). LilyGo gives 90 to 230 mA or more with Wi-Fi on, little beside the 10 W of the Gaggiuino board's supply, an
IRM-10-5 (DERIVED, not measured). No battery is needed. The red charge light may glow or blink without one.

**USB and J1 share that 5 V.** A PC on the display's USB-C would also feed the Gaggiuino board, and the machine's supply
would feed the PC. So flash the display over USB with J1 unplugged, and never connect USB with the machine powered.

## 5. Firmware

`env:display-wide-191`: upstream's display firmware with [the wide layout and the drinks UI](../../ui-wide/README.md) and
the module's features ([overview.md](../architecture/overview.md) section 3.2). It carries the BlackPill's builds and
updates it over J1 at each start, as the module does.

First install, J1 unplugged:

```bash
bash scripts/build_webui.sh
bash fork/scripts/build/build_controller_images.sh
python -m platformio run -e display-wide-191 -t upload --upload-port <port>
```

If the port does not appear, hold BOOT, press and release RST, then release BOOT. CI also keeps the first-install image of
each pull request for 7 days (`display-wide-191-factory`, written at 0x0). It is for the bench only: it and the BlackPill
builds inside it are stamped `v0.0.0-g<sha>` with GitHub's merge commit, which no branch keeps. For the first install on
the machine, take `display-wide-191-factory.bin` from a test build or release that lists it and write it at 0x0, or run the
commands above on a clean checkout of `master`.

Updates over Wi-Fi ask the release for `display-wide-191-firmware.bin`, which test builds and releases carry
([releasing.md](../runbooks/releasing.md) section 8.1).

`display-wide-demo` is for a desk only: its controller is made up, and it cannot talk to a real one.

## 6. Before the swap

The display starts with default settings. Carry the module's over:

1. In the module's web UI, export the settings and all profiles. `settings.json` holds the Wi-Fi password in plain text.
2. Import both files in the display's web UI and save the settings. Imported profiles get new IDs, so set again
   everything that names one: the favourites, the selected profile, the startup profile and a Mahlkönig grinder's recipe
   profiles. A machine configuration imported from a file (Settings, Machine) is in neither export: export it there and
   import it on the display before the settings.
3. Set up the drinks on the web UI's Drinks page, after the profiles: a drink names its profile by ID.
4. The settings file also holds the boiler's step response from the module's last autotune, which sets the heater-rise
   check's window. A module on an older version doesn't export it: its controller log has the values, in the line `Heater
   rise window ...` of the controller's start. Add them to `settings.json` before the import, as
   `"boilerStep": "delay,lag,rise"`. If the line shows zeros or 14 s, 8.5 s and 1.0 C/s (the machine profile's stand-in),
   or there is none, run the PID autotune instead.

## 7. The first start on the machine

The way back is the module: move the four wires over again, with the machine unplugged. It keeps its settings.

1. On a PC's USB, J1 unplugged: the screen shows that no controller answers. Measure 5 V between `VSYS` and `G`.
2. Machine unplugged at the wall: move the four wires (section 2). Unplug the display's USB.
3. Set the machine up as [mains-test-rules.md](../safety/mains-test-rules.md) says, then power it.
4. The display links to the controller, and the web UI shows the controller's log and the versions of both boards.
5. With the pump and heater at rest, touch the glass with a wet finger and wipe it with a cloth: nothing may start
   ([#441](https://github.com/pvyleta/gaggimate/issues/441)). The owner skipped this on 2026-12-28.
   Drop water on the glass: Stop still works during a flush.
6. One flush, one shot stopped by hand, one drink with steam after it.
7. An update over Wi-Fi.

## 8. Sources

LilyGo's `LilyGo-AMOLED-Series` at `1f2f3fb6` (`README.MD`, `src/LilyGo_AMOLED.h`,
`schematic/T-Display-S3-AMOLED-Touch.pdf`) and `T-Display-S3-AMOLED` at `edd13333` (`image/T-Display-S3-AMOLED.jpg`), read
2026-12-23.
