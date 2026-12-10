# The owner's Gaggia Classic after the Gaggiuino install

What the owner's machine is, part by part, after the Gaggiuino install that the fork's firmware runs on: how each part is
switched or read, what the install changed for safety, and what of it is established and how. It is for anyone reasoning
about the hardware or its hazards; the [hazard log](../safety/hazard-log.md) rests on it. How the machine is operated (hot
water, steam, Standby, the rockers and lamps) is in [gaggia-classic.md](gaggia-classic.md); the board and its pin map are
in [gaggiuino-v3-board.md](gaggiuino-v3-board.md).

## 1. The machine and its install

The machine is a Gaggia Classic, not a Classic Pro (the owner, 2026-12-10); its year is not recorded (section 4). The
module runs it with the machine profile `gaggia-classic`, "Gaggia Classic (1991–2014)", upstream's revision 1
(`web/src/data/machineProfiles/gaggia-classic.json`).

It was converted the standard Gaggiuino way, which the owner confirmed on 2026-12-10: both thermostats removed, the
thermocouple in the brew thermostat's hole and the SSR in the steam thermostat's place, and a resettable cutout added in
the steam thermostat's place. The rest of what this page takes from Gaggiuino's guides describes the standard install and
is UNVERIFIED for this machine (section 4).

Sources: Gaggiuino's install guides at `gg-docs` `6da98ab` ([sources.md](sources.md)): `docs/learning/wiring-basics.md`,
`docs/guides-stm32/3pln-stock-wiring-integration.md`, `docs/guides/machine-specific-guide.md` and the parts list in
`docs/README.md`; Gaggiuino's legacy firmware at `gg-legacy` `bddc57a`; the board's schematic, through
[gaggiuino-v3-board.md](gaggiuino-v3-board.md).

## 2. The parts

| Part | What it is and how it is switched or read | Established |
|---|---|---|
| Boiler and heater | The Classic's single boiler with its heating element. Switched through an external SSR on J9 SSR1: PA15 drives an NPN (Q12) that pulls the gate of a P-FET (Q11), which puts 5 V on the SSR's input (L-013). At full power the reading rose 1.48 C/s, after 9 s of dead time (T-27's autotune) | Board VERIFIED (schematic); heating rate BENCH |
| Thermostats | Both removed in every Gaggiuino install. The brew thermostat's two wires are joined by a jumper and its threaded hole takes the thermocouple; the steam thermostat's two wires go to the SSR's AC side. Some kits put a resettable cutout in the steam thermostat's place; without one the place stays empty (`wiring-basics.md`, `3pln-stock-wiring-integration.md`). This machine has one, in series with the heater, rated 180 to 185 C | The owner's statement (2026-12-10) |
| Boiler thermal fuse | On top of the boiler, kept by Gaggiuino: "crucial for safety". On the 2009 120 V Classic schematic the neutral passes through it, so it would cut the whole machine (`machine-specific-guide.md`). Fitted here and rated 180 C, the owner's reading of the part (L-T94-1) | Owner's reading; not seen by an agent |
| Pump thermal fuse | The Classic also has one at the pump; Gaggiuino's installs keep it (`wiring-basics.md`) | UNVERIFIED here |
| Thermocouple | K-type, ungrounded, M4 thread, screwed "barely finger-tight" with thermal paste into the brew thermostat's hole (parts list, `3pln-stock-wiring-integration.md`). On J4 to a MAX31855K, read by software SPI: SCK PA5, CS PA6, data PB4 (L-018, `ControllerConfig.h`). The low-voltage side floats so that the thermocouple can be read; it must not be joined to earth (`machine-specific-guide.md`) | Board VERIFIED; its place the owner's statement (2026-12-10); the probe type UNVERIFIED here |
| Pump | The Classic's vibratory pump on J12. PA1 lights the LED of the optotriac OK2 (MOC3021M) through 470 ohm, which fires the triac TR1 (Z0107MN) (L-011). The firmware skips whole mains cycles to dim it (PSM), timed by the zero-cross detector OK1 on PA0, 100 edges a second on 50 Hz mains (L-180) | VERIFIED (schematic), BENCH |
| Brew valve | The Classic's 3-way solenoid valve on J13, switched by the AC SSR K1, which PC13 drives through an NPN pair (L-012). In Gaggia's design the valve, unpowered, closes the boiler off and vents the group head to the drip tray; powered, it opens the boiler to the group | Board VERIFIED; the rest state UNVERIFIED here |
| Over-pressure valve (OPV) | Sends the pump's water back to the tank above its setting. Gaggiuino asks for 10 to 12 bar (`machine-specific-guide.md`); here it holds about 11 bar ([gaggia-classic.md](gaggia-classic.md) section 1) | BENCH 2026-12-09 |
| Pressure transducer | 0 to 1.2 MPa (12 bar), 5 V supply, 0.5 to 4.5 V out (Gaggiuino's parts list); set to 12 bar in GaggiMate. Mounted on a T-fitting between pump and boiler or on a pressure tap block at the group (two options in the guide). On J6 to AIN0 of the ADS1015 at 0x48 on the 5 V side, which reaches I2C1 (PB6, PB7) through a TXS0102 level shifter (L-016, L-017) | Board VERIFIED; range set by the owner; mounting UNVERIFIED here |
| Brew and steam rockers | Rewired as dry contacts to J7 (PC14 brew, PC15 steam), read with the processor's pull-ups (L-123); latching | VERIFIED (board), BENCH (latching) |
| Power | The board's own supply PSU1 (IRM-10-5, 5 V) and a 3.3 V regulator (L-030). In the stock-wiring install the board's mains line comes from the brew switch's feed, after the machine's power switch (`3pln-stock-wiring-integration.md`), so the power switch removes power from the board, the module and every load | DERIVED from the guide; UNVERIFIED here |
| Isolation | The zero-cross detector, the pump triac and the valve SSR reach the processor's side through optocouplers or an SSR (L-031) | VERIFIED (schematic) |
| Controller | A BlackPill with an STM32F411CE and a 25 MHz crystal, in the board's socket (L-155); runs the fork's port of GaggiMate's controller | VERIFIED (chip), DERIVED (crystal) |
| Display module | A generic ESP32-S3 N16R8 on J1 (5 V, TX, RX, GND), 460800 baud (L-157); runs GaggiMate's headless display firmware ([module.md](module.md)) | VERIFIED |

## 3. What the install changes for safety

A stock Classic has two thermostats that switch the heater and a thermal fuse behind them. After the install the SSR and
the firmware do the thermostats' job: one thermocouple feeds both the temperature control and the over-temperature
cut-off. The stops that do not depend on any reading are the resettable cutout (in series with the heater, 180 to
185 C) and the thermal fuse (180 C); at about the same temperature, either may open first. Everything that can keep a load
switched on in hardware (a shorted SSR, triac or valve SSR) is beyond the firmware, as a welded thermostat was on the stock
machine. The [hazard log](../safety/hazard-log.md) takes it from there.

Gaggiuino's own legacy firmware (`gg-legacy`) stopped the heater, pump and steam on a reading of 0 C or below or of 170 C
or more, as GaggiMate does; switched the heaters off when steam had been left on for its timeout; opened the valve at idle
to release pressure; and ran a 5 s hardware watchdog (`src/gaggiuino.ino` `sysHealthCheck()`,
`src/peripherals/internal_watchdog.h`). It did not check that the boiler warms while the heater runs.

## 4. Not recorded

Record each here the first time it is read off the machine or its manual.

- Which year of Classic it is, and with it which solenoid valve and boiler it has.
- Whether the harness is the guide's stock-wiring integration or a custom one, which decides whether the power switch
  feeds the board.
- Which SSR switches the heater.
- Whether the kitchen circuit has an RCD.
