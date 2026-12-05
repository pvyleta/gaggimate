# ADAPTER: an ESP32-S3 in the BlackPill socket

PLAN phase 2. Evidence IDs (L-, R-, Q-, D-) refer to [LEDGER.md](LEDGER.md). Current
state is in [HANDOVER.md](HANDOVER.md).

As of 2026-12-05. Nothing here has been built or measured. Statuses follow the ledger:
VERIFIED (read from a primary source), DERIVED, UNVERIFIED, BENCH.

## 1. Outcome of the search (Q-04)

An existing board fits the socket, so a custom adapter is probably not needed.

**RedPill for GaggiaBoard V2/V3**, a PCBWay shared project:
<https://www.pcbway.com/project/shareproject/RedPill_for_GaggiaBoard_V2_V3_e27929bf.html>

| Fact | Status |
|---|---|
| Published 2026-01-05 by a PCBWay member named "The Vas". One-line description: an ESP32-S3 "pill" for GaggiaBoard V2/V3. | VERIFIED (page text) |
| Licence on the page: CC BY-SA 3.0. | VERIFIED (page text) |
| Offered as PCB only or PCB with assembly. Gerber zip, BOM csv and a schematic image are linked (JavaScript links, no direct file URLs). No price shown. No source repository linked. | VERIFIED (page text) |
| One image file on the page is named for GaggiMate ("mounted redpill for gaggimate.png"). The description says nothing about firmware; the only claim is in a comment (next row). | VERIFIED (page text) |
| Two comments, read 2026-12-05 (a plain-text extraction of the page does not show them). A member asked "For what this is?" (2026-02-06). The author answered on 2026-02-07: "I used it to convert GaggiaBoard V2 to be Gaggimate LEGO compatible e.g." That names V2 only. No firmware, photos or test results are shown anywhere on the page. | VERIFIED (comment text), UNVERIFIED (that it ran GaggiMate, and on V3) |
| The schematic image (below) was read directly. It is the only source for section 2. | VERIFIED (image), single source |

Other searches (BlackPill-footprint ESP32-S3 boards, a WeAct ESP32-S3 Black Pill, a socket
adapter for GaggiMate) found no other drop-in board. A GitHub project named
`lszlfrng/espresso-hat` appeared in results but returned 404 at both
`www.github.com` and `github.com`.

**Prior art (LEDGER L-132, L-133).** Nobody was found who ran GaggiMate on a Gaggiuino
board. The closest case is upstream issue #119: a legacy-Gaggiuino Classic Pro whose owner
swapped the controller for a GaggiMate Pro PCB and screen, reusing the sensors ("more or less
a drop-in replacement"). The maintainer said the wiring and components are similar but was
unsure about writing a conversion guide. "Lego" in GaggiMate's docs is a parts list for a
DIY build with a display, not a conversion route. So the RedPill route is untested by anyone
but its author.

Schematic image:
<https://pcb-files.s3.us-west-2.amazonaws.com/web/26/01/05/0519538982b1803dba14749d1851878c6db68b2084533.png>

## 2. The RedPill schematic, as read

Module U1 is an **ESP32-S3-MINI-1-N8**: 8 MB flash, **no PSRAM**. Headers J1 and J2 are
1x20 Samtec TSM-120-01-T-SV. Pin numbers are the BlackPill header positions of LEDGER 2.4.

| BlackPill pin | Net on V3 | RedPill GPIO | Firmware field (`GAGGIUINO_V3_ESP`) |
|---|---|---|---|
| P1-1 PB12 | spare | IO11 via SJ5 | none (detect divider node, unused in V3 build) |
| P1-2 PB13 | spare | IO12 | none |
| P1-3 PB14 | spare | IO13 | none |
| P1-4 PB15 | J5 pin 2 | IO8 | `ext3Pin` |
| P1-5 PA8 | SSR2 (J9) | IO47 | `altPin` |
| P1-6 PA9 | J27 UART1 TX | IO1 | `ext1Pin` |
| P1-7 PA10 | J27 UART1 RX | IO2 | `ext2Pin` |
| P1-8 PA11 | no net | IO19 (USB D-) | none |
| P1-9 PA12 | no net | IO20 (USB D+) | none |
| P1-10 PA15 | heater SSR1 (J9) | IO14 | `heaterPin` |
| P1-11 PB3 | spare | IO43 via SJ4 | none |
| P1-12 PB4 | MAX31855 MISO | IO4 | `maxMisoPin` |
| P1-13 PB5 | spare | not connected | none |
| P1-14 PB6 | I2C SCL | IO41 | `pressureScl` |
| P1-15 PB7 | I2C SDA | IO42 | `pressureSda` |
| P1-16 PB8 | HX711 D1 (J8) | IO18 | `scaleDat0Pin` |
| P1-17 PB9 | HX711 D2 (J8) | IO39 | `scaleDat1Pin` |
| P1-18, 19, 20 | 5V, GND, 3V3 | 5V, GND, 3V3 | n/a |
| P2-1, 2, 3 | 5V, GND, 3V3 | 5V, GND, 3V3 | n/a |
| P2-4 PB10 | spare | IO44 via SJ1 | none |
| P2-5 PB2 | J27 pin 6 (BOOT1) | IO0 | none |
| P2-6 PB1 | spare | not connected | none |
| P2-7 PB0 | HX711 CLK (J8) | IO17 | `scaleClkPin` |
| P2-8 PA7 | spare | not connected | none |
| P2-9 PA6 | MAX31855 CS | IO7 | `maxCsPin` |
| P2-10 PA5 | MAX31855 SCK | IO6 | `maxSckPin` |
| P2-11 PA4 | spare | not connected | none |
| P2-12 PA3 | J1 UART RX | IO44 via SJ2 | `ext4Pin` (display UART RX) |
| P2-13 PA2 | J1 UART TX | IO43 via SJ3 | `ext5Pin` (display UART TX) |
| P2-14 PA1 | pump optotriac | IO9 | `pumpPin` |
| P2-15 PA0 | zero-cross | IO21 | `pumpSensePin` |
| P2-16 NRST | J27 pin 5 | EN | none |
| P2-17 PC15 | steam switch (J7) | IO48 | `steamButtonPin` |
| P2-18 PC14 | brew switch (J7) | IO38 | `brewButtonPin` |
| P2-19 PC13 | valve SSR | IO10 | `valvePin` |
| P2-20 VB | none | not connected | none |

Other parts on the schematic:
- **3.3 V:** the module is fed from the host board's 3V3 pins. The RedPill has no regulator.
- **USB:** J3 VBUS goes through D1 (S1M, an ordinary rectifier, not a Schottky) onto the 5V
  net. USB can feed the 5V rail through the diode; the PSU cannot push back into VBUS.
- **EN** and **IO0** each have a 10 k pull-up to 3V3. There are no BOOT or EN buttons.
- **Board-detect divider:** IO40 through 100 k to IO11, with 10 k from IO11 to GND. That is
  about 300 mV, which sits on the border between GaggiMate ID 2 ("Pro Rev 1.0") and ID 3
  ("Pro Lego"). Both configs have identical GPIOs (LEDGER 4.3), so either result works with
  stock firmware. The V3 build ignores it (D-08).
- **Solder jumpers SJ1 to SJ5** choose which BlackPill pin carries IO11, IO43 and IO44.
  Their default states cannot be read from the schematic.
- Not present: any pull-down on IO9, any protection on the HX711 lines, any I2C level
  shifting.

## 3. What this changes

**Matches LEDGER 7:** every control signal (heater, SSR2, pump, zero-cross, valve, I2C,
MAX31855, switches, scale) is on the GPIO I had proposed. The RedPill follows the GaggiMate
Pro pin table, which makes the existing config valid for it.

**Did not match, now fixed in firmware:** the display UART. The RedPill puts the board's J1
UART on IO44 (RX) and IO43 (TX), not GPIO12 and 13 as LEDGER 7 proposed. The old config also
enabled a SoftWire bus on GPIO43 and 44 ("not wired on V3"), which on a RedPill would have
probed I2C onto the display link at every boot. `GAGGIUINO_V3_ESP` now uses 44 and 43 for the
UART and disables the SoftWire bus. Upstream already uses this pin pair for the display UART
on the Max board, so the firmware supports it. A custom adapter can use the same mapping.

**New items to check or decide:**

| ID | Item | What to do |
|---|---|---|
| R-11 | The module has no PSRAM, but `boards/Gaggimate-Controller.json` assumes octal PSRAM (`qio_opi`, `BOARD_HAS_PSRAM`). The framework config has boot-time PSRAM init off, so a missing chip probably does not abort the boot. Not verified. | Check the boot log on first power-up. If it fails, add a `qio_qspi` board variant without the PSRAM flag. |
| R-12 | Default state of SJ1 to SJ5 is unknown. SJ2 and SJ3 must connect IO44 and IO43 to PA3 and PA2 for the display link. | Read the gerbers, or check the real board. |
| R-13 | `ext1` to `ext3` (GPIO 1, 2, 8) reach J27 pins 3 and 2 and J5 pin 2 on the main board, and `detectAddon()` probes I2C on GPIO8 and 2. Nothing should be plugged into J27 or J5 during use. | Keep J5 and J27 empty, or check what is attached. J27 pins 5 and 6 (EN, IO0) are handy for flashing. |
| R-07 | No pull-down on IO9 (pump drive), and none on the GaggiaBoard (L-032). | Add 10 k from PA1 to GND on the main board's low-voltage side, or on a RedPill variant. |
| R-01 | No protection on the HX711 data lines (IO18, IO39), which see 5 V logic. | Protect them, or run the HX711 at 3.3 V, before connecting a scale. |
| R-14 | The only public claim that the RedPill works with GaggiMate is the author's one-line comment about a V2 board. No firmware, photos or test report, and no other user found. | Treat the first power-up as bring-up. Consider asking the author (Q-08, the owner's call). |
| R-06 | One 3.3 V source: the host IC1 (LD117AS33, 800 mA class). The module's Wi-Fi and BLE peaks must fit next to the MAX31855 and the Qwiic port. USB-only power goes through D1, so the 5V rail would sit well under 5 V and IC1 gets little headroom (DERIVED). | Check the module's current figures. Use a bench supply on the 5 V pin for bring-up, as PLAN phase 1 already does. |

**Display side (LEDGER L-107).** The J1 UART (IO44 RX, IO43 TX on the RedPill) is the link
the display firmware talks to, including the screenless `display-headless` build. "Headless"
means a display board without a screen, not a controller-only mode: the controller takes its
heater settings from the display and stops its outputs after 20 s without pings. So a
screenless setup still needs a second ESP32-S3 on J1 (PLAN phase 5).

## 4. Options

| Route | For | Against |
|---|---|---|
| **A. Order the RedPill** (recommended) | Existing design, same sockets, same GPIOs, USB diode already there, saves a first-time PCB design next to mains. | Single source, one listing, no reviews seen. Defaults and part choices must be checked from the gerbers. Module has no PSRAM. |
| B. Build the same design yourself | Full control, can add the pull-down and HX711 protection. | CC BY-SA 3.0: derived files must be shared under the same licence. A first PCB for this board. |
| C. Perfboard with a devkit | Cheapest to try. | Mechanically poor in a socket next to mains parts. Not recommended. |

Decided as the plan (D-09, owner, 2026-12-05): route A, and no custom adapter, so routes B
and C are off the table. The board is not ordered yet.

## 5. Before ordering or powering

1. Download the gerbers and BOM from the PCBWay page (needs a browser) and check the
   solder jumper defaults (R-12), the header pin length against the socket, and the pin 1
   marking. The two comments are read (L-131). Decide whether to ask the author what
   "GaggiMate LEGO compatible" meant (Q-08).
2. Phase 1: confirm the socket geometry and the pin map on the real board (R-10).
3. Decide R-07 (IO9 pull-down) and R-01 (HX711) before any load or scale is connected.
4. Power-up checks from PLAN phase 2: 3.3 V, 5 V and signal pins correct, and USB does not
   back-feed.
