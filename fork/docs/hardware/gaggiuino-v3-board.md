# The Gaggiuino PCB v3 and its BlackPill

This doc describes the board the fork's controller runs on: the Gaggiuino GaggiaBoard V3 with its socketed STM32F411
BlackPill. It covers the parts, the connectors, power and isolation, the stages that switch the heater, pump and valve,
the sensors, and the pin map of the fork's `GAGGIUINO_V3_STM32` config. It is for anyone who changes the controller's
pins or drivers, or who has to know what the hardware does when the firmware does not act.

Board facts come from the V3 Eagle schematic, `Hardware/GaggiaBoard_V3/EAGLE/GaggiaBoard_V3.sch` in `banoz/CoffeeHat`
(`ch` in [sources.md](sources.md)), and are VERIFIED unless marked otherwise; the net names in parentheses point into it.
Statements about the fork's code were read in the source on 2026-12-10. The machine around the board is in
[modded-classic.md](modded-classic.md), the module on J1 in [module.md](module.md), and what can go wrong in the
[hazard log](../safety/hazard-log.md).

## 1. The board

### 1.1 Identity and revision

The fork targets one board, the owner's: the Gaggiuino GaggiaBoard V3, also called PCB v3, with the STM32F411 BlackPill
in a socket ([ADR 1](../adr/0001-target-board-the-socketed-blackpill-gaggiuino.md)). The schematic draws the BlackPill
as a part of its own, U1 (`BLACKPILL`), on two 1x20 headers, not as an STM32 soldered to the board; the PCBWay listing
also asks for two 1x20 2.54 mm female headers for U1 (UNVERIFIED; L-001). The owner confirmed on 2026-12-05 that the
board is this socketed v3, and on 2026-12-06 that its BlackPill is an STM32F411 BlackPill from the official Gaggiuino
distribution of the PCB v3 era, which the owner calls "Gen 2" (L-003).

Later revisions are not drop-in replacements. Community listings say that PCB v3.1 and v4 have the STM32 soldered on
(UNVERIFIED). The V4 README adds a USB-C port (J15) and puts SWD on J27, which on the V3 is the USART1 header (L-002,
`ch:Hardware/GaggiaBoard_V4/README.md`). The V3.1 and V4 schematics were not read.

The V3 README is marked "WIP", so the real board could differ from the Eagle file in small ways (L-004). The bring-up
checked each input and output on the owner's board (T-12, T-13), which closed that doubt for the parts the controller
uses (the hazard log's former risk R-10), and the machine has run on the board daily since 2026-12-07. Connectors and
nets the controller does not use were not checked.

The owner's machine has no hardware scale, no ToF distance sensor and no LED controller (the owner, 2026-12-06; L-003).

### 1.2 Parts

The parts that matter to the firmware (parts list of the schematic; L-010, and the nets of L-011 to L-018):

| Ref | Part | Role |
|---|---|---|
| U1 | BlackPill (STM32F411), socketed | The controller (section 3) |
| U2 | MAX31855K | Thermocouple amplifier (section 7.1) |
| U4 | ADC, drawn as `ADC_ADS1015` | Pressure input (section 7.2) |
| U5 | TXS0102 | I2C level shifter between 3.3 V and 5 V (section 7.2) |
| IC1 | LD117AS33 | 3.3 V regulator (section 4.1) |
| PSU1 | IRM-10-5 | AC-DC module, 5 V from mains (section 4.1) |
| B1, Q10, OK1 | Bridge rectifier, transistor, optocoupler | Zero-cross detector (section 5) |
| Q12, Q11 | Dual NPN, dual P-FET | The two 5 V outputs on J9 for external SSRs (section 6.1) |
| OK2, TR1 | MOC3021M optotriac, Z0107MN triac | Pump drive (section 6.2) |
| T1, T2, K1 | NPN pair, AQH-type AC SSR | Brew valve drive (section 6.3) |

## 2. Connectors

### 2.1 The connectors

| Connector | Pins (as drawn) | Use on the owner's machine |
|---|---|---|
| J1 (JST, 4 pin) | 1 = 5 V, 2 = UART2_RX (PA3), 3 = UART2_TX (PA2), 4 = GND | The link to the ESP32-S3 module (section 2.2) |
| J2 (Qwiic) | 1 = GND, 2 = 3.3 V, 3 = SDA, 4 = SCL (I2C1) | Not used (section 2.3) |
| J4 (3.5 mm) | 1 = T-, 2 = T+ | The boiler thermocouple (section 7.1) |
| J5 (JST, 2 pin) | 1 = GND, 2 = PB15 | Not used |
| J6 (JST, 3 pin) | 1 = 5 V, 2 = GND, 3 = pressure signal to ADC AIN0 | The pressure transducer (section 7.2) |
| J7 (JST, 3 pin) | 1 = GND, 2 = PC15 (steam), 3 = PC14 (brew) | The brew and steam rockers (section 7.3) |
| J8 (JST, 5 pin) | 1 = PB8, 2 = PB0, 3 = GND, 4 = 5 V, 5 = PB9 | Scale; nothing fitted (section 7.4) |
| J9 (JST, 3 pin) | 1 = GND, 2 and 3 = switched 5 V (SSR outputs) | The heater SSR, and SSR2 (section 6.1) |
| J10, J11 | Mains in | Mains |
| J12 | Pump (mains side) | The vibratory pump (section 6.2) |
| J13 | 3-way valve (mains side) | The brew valve (section 6.3) |
| J27 (JST, 6 pin) | 1 = 3.3 V, 2 = UART1_RX (PA10), 3 = UART1_TX (PA9), 4 = GND, 5 = NRST, 6 = BOOT1 (PB2) | Not used |

### 2.2 J1: the link to the module

J1 was meant for Gaggiuino's Nextion screen. Gaggiuino's own headless ESP32 module plugs into J1 in the screen's place,
with the same cable ([module.md](module.md), L-134), and the owner's generic ESP32-S3 N16R8 module uses it the same way:
the cable is unchanged, the module's GPIO17 transmits to PA3 and its GPIO18 receives from PA2, and the module takes its
5 V from pin 1 (L-135; the TX and RX roles DERIVED from L-134). Gaggiuino's docs warn that the blue and yellow wires of
pre-made cables may be swapped against the schematics (L-134); on the owner's cable the link runs (BENCH, L-157).

On the BlackPill, J1 is USART2, `Serial2` in the controller (`-DENABLE_HWSERIAL2` in `fork/platformio.ini`), at
460800 baud (`gm_uart::DEFAULT_BAUD` in `lib/NanoPbComm/src/uart/UartFraming.h`). The framing and the channels are in
[overview.md section 4](../architecture/overview.md#4-the-j1-link). The controller keeps PA3 an input until the UART
claims it (`GaggiMateController::setup()`).

For flashing, the owner keeps J1 connected with the machine unplugged at the wall; the module's USB-C cable comes off
before mains goes back on ([releasing.md](../runbooks/releasing.md)).

### 2.3 Connectors the fork does not use

- **J27** carries USART1 (PA9, PA10), NRST and BOOT1 (PB2). Legacy Gaggiuino ran an ESP on USART1 (section 10.1).
- **J5** carries PB15 alone.
- **J2**, the Qwiic connector, sits on the 3.3 V side of I2C1, the ADC's bus (section 7.2). A device plugged in there
  would share the bus with the pressure readings (DERIVED).
- GaggiMate's add-on probing (the `ext1Pin` to `ext3Pin` fields) is compiled out on the STM32, and the config sets those
  pins to 0 (`GaggiMateController.cpp`, `ControllerConfig.h`).

## 3. The BlackPill

### 3.1 The module and its chip

The BlackPill on the owner's board carries an STM32F411xC/E: read over SWD, DEV_ID 0x431, 512 KB of flash, not
read-protected (BENCH, L-155). The build uses STM32duino's `blackpill_f411ce` variant, which assumes a 25 MHz crystal.
That the owner's BlackPill has one is DERIVED: the Gaggiuino Gen 3 firmware that ran on it before ran the PLL from HSE
with PLLM 23, PLLN 490 and PLLP 4 (about 133 MHz), a setting that only makes sense with a 25 MHz crystal, and USB
enumerates under the fork's build (L-155). The clocks are in
[stm32-port.md section 3.3](../architecture/stm32-port.md#33-clocks).

The BlackPill's USB-C port uses PA11 and PA12, which have no net on the V3 (L-019), so it is free for the controller's
log over USB CDC with the board in place. The ST-Link reaches the chip on the BlackPill's own SWD pins (PA13, PA14),
which the bootloader never takes
([firmware-update.md section 5.1](../architecture/firmware-update.md#51-the-first-instructions-outputs-off-and-the-watchdog)).

STM32duino's variant names PC13 as `LED_BUILTIN` and PA0 as `USER_BTN` (`variant_BLACKPILL_F411CE.h` in the installed
core). On the V3 those pins are the valve and the zero-cross input. The core's fault handlers and a failed
`configASSERT` blink `LED_BUILTIN`, so the controller env sets `-DLED_BUILTIN=PB1`, a spare net (`fork/platformio.ini`).

BlackPills differ from maker to maker. The firmware is meant to run on any of them that has an STM32F411CE and a 25 MHz
crystal, and where a part on the BlackPill matters, the docs and the firmware assume the less favourable one ([ADR 35](../adr/0035-blackpills-are-assumed-the-less-favourable-variant.md)).
Whether the owner's board has an LED on PC13 was not checked (UNVERIFIED), and nothing depends on it.

| Part | On WeAct's boards (schematics V2.0 and V3.1; VERIFIED) | Assumed | What it means on the V3 |
|---|---|---|---|
| LED on PC13 | A blue LED and its resistor from 3V3 to PC13: 1 kohm on V2.0, 1.5 kohm on V3.1 | Present, of any colour, drawing 3 mA or less from PC13 (with a red LED, about 560 ohm or more) | While PC13 floats, it can open the valve (section 4.3). Once the firmware drives the pin, the LED is lit while the valve is shut and dark while it is open, which is harmless: PC13 may sink up to 3 mA (STM32F411 datasheet, note 2 to the pin table), and WeAct's LED draws well under 1 mA. A board whose LED draws more is not supported until its LED or resistor comes off |
| KEY button on PA0 | To GND, through 330 ohm on V3.1 | Present | PA0 is the zero-cross input (section 5). Pressing the button holds it low, so no zero-cross edges arrive: a running pump stops with error 64 (the zero-cross watchdog, H-05 in the hazard log). Not to be pressed while the machine runs |
| NRST and BOOT0 buttons | Present | Present | Holding NRST, or starting the STM32's ROM bootloader with BOOT0, leaves every output floating for as long as it lasts: only with the machine unplugged at the wall (section 4.3) |
| Crystal | 25 MHz | 25 MHz | STM32duino's `blackpill_f411ce` variant, and so the build's clocks, assume it. Other crystals are not supported |
| Chip | STM32F401CC, F401CE or F411CE | F411CE | The build targets the F411CE (512 KB flash, 128 KB RAM). An F401 board is not supported |

### 3.2 Header map

From the `BLACKPILL` device in the schematic library. `P1` is one 1x20 header, `P2` the other. The numbers match the
usual WeAct BlackPill pinout.

| Header | Pins 1 to 20 |
|---|---|
| P1 | 1 PB12, 2 PB13, 3 PB14, 4 PB15, 5 PA8, 6 PA9, 7 PA10, 8 PA11, 9 PA12, 10 PA15, 11 PB3, 12 PB4, 13 PB5, 14 PB6, 15 PB7, 16 PB8, 17 PB9, 18 5V, 19 GND, 20 3V3 |
| P2 | 1 5V, 2 GND, 3 3V3, 4 PB10, 5 PB2, 6 PB1, 7 PB0, 8 PA7, 9 PA6, 10 PA5, 11 PA4, 12 PA3, 13 PA2, 14 PA1, 15 PA0, 16 NRST, 17 PC15, 18 PC14, 19 PC13, 20 VB |

Each BlackPill pin is wired to a net named after the pin, so the firmware uses STM32duino's pin names (`PA15`, `PC13`
and so on) as they are, and the pin map in section 8 is the schematic read straight across.

### 3.3 Spare pins

These nets reach only BlackPill pins: PB1, PB5, PB12, PB13, PB14, PA4 (SPI1_NSS), PA7 (SPI1_MOSI), and PB10 and PB3
(I2C2). PA11 and PA12 have no net (L-019). The fork uses PB1 as the fault-blink pin (section 3.1).

## 4. Power and isolation

### 4.1 Supply rails

PSU1, an IRM-10-5 AC-DC module, makes 5 V from mains. IC1, an LD117AS33 (800 mA class), makes the 3.3 V rail from it,
and the BlackPill's own 3V3 header pins are wired to that same rail (nets `3V3`, `5V`; L-030). The 5 V rail feeds the
ADC, the 5 V side of the level shifter, the pressure transducer (J6), J8, the two SSR outputs on J9 and the module on J1.
The 3.3 V rail feeds the MAX31855, the I2C pull-ups, J2 and J27, and the zero-cross detector's pull-up.

Where the board's own mains comes from depends on the harness. In Gaggiuino's stock-wiring install it comes from the
brew switch's feed, after the machine's power switch, so the power switch cuts the board, the module and every load
([modded-classic.md](modded-classic.md); DERIVED from the guide, UNVERIFIED for this machine).

With the machine unplugged at the wall, the board runs from the BlackPill's USB-C or from the ST-Link. On the bench of
2026-12-06 the ADC on the 5 V side answered, and the board stayed up with only the ST-Link connected; which source fed
the 5 V rail was not established (BENCH, L-155).

### 4.2 Isolation from mains

The circuits tied to mains (the zero-cross detector, the pump's triac and the valve's SSR) reach the processor's side
only through the optocouplers OK1 and OK2 or the SSR K1 (schematic parts list; L-031). PSU1 is an isolated module: Mean
Well's IRM-10 specification gives a withstand voltage of 3 kVAC from input to output (VERIFIED, datasheet, as recorded in
[#193](https://github.com/pvyleta/gaggimate/issues/193)). So the low-voltage side is isolated from mains (DERIVED).
The heater's SSR sits off the board and takes only the 5 V from J9 on its input side.

The board still carries mains next to its low-voltage side. Never touch or probe it while it is plugged in, except with
the setup in [mains-test-rules.md](../safety/mains-test-rules.md) (hazard log H-12).

### 4.3 The outputs at power-up and reset

After a reset the processor's pins float until code sets them, and PA15, the heater's pin, comes out of reset as JTDI
with an internal pull-up. The board holds the heater, SSR2 and pump off through that time, and the valve only on a
BlackPill without an LED on PC13:

- PA15 (heater), PA8 (SSR2) and PC13 (valve) have 3.3 kohm pull-downs (R6, R7, R9), and the P-FET gates on the J9
  outputs are pulled up to 5 V, which keeps them off (L-032; nets `PA15`, `PA8`, `PC13`).
- Against PA15's internal pull-up (30 to 50 kohm, STM32F411 datasheet) the pull-down holds the pin at 0.33 V or less,
  below what the heater stage's NPN needs to conduct (DERIVED, hazard log H-04).
- PA1 (pump) has no pull-down (L-032; net `PA1`). A floating input sources no current, and the MOC3021M's LED needs up to
  15 mA to fire the optotriac (MOC3021M datasheet), so the pump stays off as well (DERIVED, hazard log H-04).
- PC13 (valve), on a BlackPill with an LED from 3V3 to PC13, which the docs assume (section 3.1): the LED and its resistor
  R pull the floating pin up against R9, to (3.3 V - Vf) x 3.3 kohm / (3.3 kohm + R), where Vf is the LED's forward
  voltage at the fraction of a milliamp that flows. The valve stage (section 6.3) is a Darlington pair of MMBT2222A
  behind R4. It starts to conduct at two base-emitter drops, about 1 V at room temperature and less when warm, and with
  the pair's gain the milliamp or so that lights K1's LED takes only microamps at its input, which R4 does not stop
  (DERIVED). A blue LED (Vf 2.4 V or more)
  with 1 to 1.5 kohm, as on WeAct's boards, holds the pin at 0.6 to 0.7 V, below that by a few tenths of a volt. A red,
  yellow or green LED (Vf about 1.6 V) with 1 kohm lifts it to about 1.3 V, above it: **the valve can open while PC13
  floats** (DERIVED, not measured).

Nothing in the firmware gives PC13 to the RTC, which could otherwise drive it even through a reset (STM32F411 datasheet,
note 3 to the pin table; a search of the sources).

The firmware drives the four outputs off on top of that, as early as code can run. The bootloader drives them low as
push-pull outputs within its first 34 instructions after every reset
([firmware-update.md section 5.1](../architecture/firmware-update.md#51-the-first-instructions-outputs-off-and-the-watchdog)).
Every controller image does it again in the first call of its own `Reset_Handler`, `SystemInit()`, which the build wraps
(`__wrap_SystemInit()` in `fork/stm32/lib/runtime/src/gm_failsafe.cpp`, `-Wl,--wrap=SystemInit`): about 200 instructions
after a reset, before `.data`, `.bss`, the constructors or the clocks, so an image flashed without the bootloader no longer
leaves them floating until `setup()` (VERIFIED, disassembly; the build fails if `Reset_Handler`'s first call is anything
else, `fork/scripts/build/stm32_sources.py`). `setup()` in `src/controller/main.cpp` does it a third time.
Read over SWD, the outputs were low from 2 ms after a reset (BENCH, L-168). The fail-safe drives the same list off on
every fault ([faults-and-watchdog.md section 2](../architecture/faults-and-watchdog.md#2-the-fail-safe-stop)).

So on a BlackPill with an LED on PC13, the valve may be on while PC13 floats:

| When | For how long |
|---|---|
| After any reset, until the first instructions | Microseconds |
| At power-up, while the chip holds itself in reset after the supply comes up | 0.5 to 3 ms (tRSTTEMPO, STM32F411 datasheet, VERIFIED) |
| While NRST is held, a debugger holds the core in or just after reset (every flash over the ST-Link), or the ROM bootloader runs (BOOT0, DFU) | As long as it lasts |

In the first two, K1 conducts while its LED is lit and then to the end of that mains half-cycle, so the valve gets at most
the time PC13 floats plus one half-cycle, about 13 ms (11 ms at 60 Hz), with the pump off; whether a solenoid valve moves in that time is UNVERIFIED. The third happens only
when flashing over a cable, which is done with the machine unplugged at the wall (AGENTS.md hard rule 1). That rule is
the one thing a board with an LED on PC13 needs that a board without one does not.

## 5. The zero-cross detector

Mains reaches the bridge B1 through two 220 kohm resistors (R20, R21). Its output drives, through R15 and the transistor
Q10, the LED of the optocoupler OK1, whose output goes to PA0 with a 10 kohm pull-up (R14) to 3.3 V (nets `AC_P`,
`AC_N`, `N$36`, `N$37`, `N$44`, `N$45`, `N$7`, `PA0`; L-015). The pulse's polarity was not worked out from the netlist.
Legacy Gaggiuino and GaggiMate both count falling edges (L-042; `PSM(..., FALLING, ...)` in `DimmedPump.cpp`), and that
works on the machine: at a power-on on mains the controller measured 99 and then 100 edges a second on the owner's
50 Hz mains (BENCH, L-180), that is one edge per half-cycle (DERIVED). GaggiMate's pump code then divides by 2
([gaggimate.md section 6.4](../architecture/gaggimate.md#64-pump-dimming)). With the machine unplugged, PA0 sees no edges
(L-155).

PA0 is the config's `pumpSensePin`, on EXTI0. The pump's gate depends on it: GaggiMate's PSM library writes PA1 only at
a zero-cross edge, so if the detector failed (OK1, one of its resistors, or an open joint on PA0) while mains still
reached the triac, no ordinary stop would lower a gate that was high (L-196). The zero-cross watchdog closes that gap:
once an edge has been seen, a gap of more than 25 ms (`EDGE_TIMEOUT_MS` in
`fork/stm32/lib/runtime/src/gm_zero_cross_logic.h`) cuts the gate within 27 ms and latches error 64
(`ERROR_CODE_ZERO_CROSS`) until a restart (T-71; hazard log H-05;
[faults-and-watchdog.md section 6](../architecture/faults-and-watchdog.md#6-the-zero-cross-watchdog-of-the-pumps-gate)).
It must not be weakened (AGENTS.md, hard rule 1).

## 6. Outputs

All four outputs switch their load on with HIGH (`GaggiuinoV3Outputs.h`, section 8.2).

### 6.1 J9: the heater SSR and SSR2

PA15 and PA8 each drive, through a 10 kohm base resistor (R34, R33), one half of a dual NPN (Q12), which pulls the gate
of one half of a dual P-FET (Q11) low. Q11 then puts 5 V on J9 pin 2 or 3; pin 1 is GND. The gates have 120 kohm
pull-ups to 5 V (R31, R32) (nets `N$46` to `N$49`, `N$10`, `N$6`; L-013). J9 thus gives a 5 V DC control signal for an
external SSR on each output, not a mains output of its own.

The V3 README maps PA15 to SSR1 and PA8 to SSR2. Which of J9's pins 2 and 3 is which was not resolved from the netlist
(UNVERIFIED; L-014).

- **SSR1, PA15: the heater.** On the owner's machine it drives the external SSR that switches the boiler's heater,
  wired where the steam thermostat was ([modded-classic.md](modded-classic.md)); that this SSR hangs on PA15's output is
  DERIVED from the boiler following the controller's PID in daily use. Which SSR it is is not recorded (Gaggiuino's
  parts list names an SSR-40DA; hazard log H-03). Nothing on the board limits how long it stays on: the boiler
  temperature cut-offs are the controller's (section 7.1), and an SSR that fails short is stopped only by the resettable
  cutout, the boiler's thermal fuse and the power switch (hazard log H-03).
- **SSR2, PA8.** GaggiMate drives it as the alt relay, the grinder relay by default, on only during a grind process
  ([gaggimate.md section 6.6](../architecture/gaggimate.md#66-the-alt-relay), L-126). Legacy Gaggiuino never drove PA8
  (section 10.1). The owner assumes nothing is wired to SSR2; J9 itself was not looked at
  ([#192](https://github.com/pvyleta/gaggimate/issues/192)).

### 6.2 The pump: optotriac and triac

PA1 lights the LED of OK2, a MOC3021M random-phase optotriac, through R1 (470 ohm). OK2 fires TR1, a Z0107MN triac, which
switches the pump on J12. A snubber of R13 (220 ohm) and C5 (10 nF) sits across the triac (nets `N$39`, `N$8`, `N$9`,
`PUMP_P`; L-011). While the LED is lit, the optotriac fires the triac again whenever its current falls, so a gate left
high runs the pump at full power on every cycle
([faults-and-watchdog.md section 6.1](../architecture/faults-and-watchdog.md#61-the-gap-it-closes)).

GaggiMate dims the pump by pulse skipping (the PSM library), timed by the zero-cross detector (section 5;
[gaggimate.md section 6.4](../architecture/gaggimate.md#64-pump-dimming)). A triac or optotriac that fails short runs
the pump whatever the firmware does (hazard log H-06).

### 6.3 The brew valve: K1

PC13 drives, through R4 (10 kohm), a Darlington pair of MMBT2222A (T1's emitter on T2's base) that lights the input LED
of K1, an AQH-type AC SSR, from 5 V through R8 (220 ohm). R9 (3.3 kohm) pulls PC13 down (schematic, VERIFIED). K1 switches
`AC_P` to J13 pin 1, the 3-way valve (nets `PC13`, `N$14`, `N$12`, `N$11`, `N$13`, `3WAY`; L-012). In Gaggia's design
the valve, unpowered, closes the boiler off and vents the group head to the drip tray (UNVERIFIED for this machine,
[modded-classic.md](modded-classic.md)). A K1 that fails short keeps the valve open (hazard log H-06).

## 7. Sensors and inputs

### 7.1 The thermocouple amplifier

U2 is a MAX31855K, supplied from 3.3 V, with CS on PA6, SCK on PA5 and MISO on PB4. The thermocouple plugs into J4, a
3.5 mm jack: pin 1 is T-, pin 2 is T+, each through a ferrite bead (nets `SPI1_*`, `PA6`, `N$3`, `N$4`, `N$26`, `N$5`;
L-018). The pins are SPI1's, but the controller reads the chip by software SPI every 250 ms (`Max31855Thermocouple`;
[stm32-port.md section 6.5](../architecture/stm32-port.md#65-the-thermocouple-filter)).

Its readings are the only input of the boiler temperature cut-offs. Heater, pump, valve and SSR2 go off, with error 4
latched until a restart, on a filtered reading above 170 C (`MAX_SAFE_TEMP`), or when 10 of the last 20 reads have
failed, a read of 0 C or below counting as failed
([stm32-port.md section 4.4](../architecture/stm32-port.md#44-the-boiler-temperature-cut-offs), hazard log H-01). A
thermocouple that works loose or whose leads short together can read low but plausible and pass every cut-off; the
heater-rise check that would catch it is built but switched off
([ADR 26](../adr/0026-the-heater-rise-check-is-off.md), hazard log H-02).

### 7.2 The pressure ADC

U4 is drawn as an ADS1015. Its ADDR pin is tied to GND, so its address is 0x48; AIN1 to AIN3 are tied to GND; AIN0 takes
the pressure signal from J6 pin 3 with no divider; VDD is 5 V (nets `GND`, `PRESSURE`, `5V`; L-016). J6 supplies the
transducer with 5 V (pin 1) and GND (pin 2).

I2C1 (PB6 SCL, PB7 SDA) has 10 kohm pull-ups to 3.3 V (R23, R24) and the Qwiic connector J2 on the 3.3 V side. U5, a
TXS0102, translates it to the 5 V side, where the ADC sits (nets `I2C1_SCL`, `I2C1_SDA`, `N$22`, `N$38`; L-017).

The design expects an ADS1015: the legacy `SINGLE_BOARD` build uses one at 0x48 (L-041, section 10.1). On the owner's
board the boot check timed a conversion at the slowest data rate at 7,849 to 7,856 us, which is an ADS1015 (BENCH,
L-155). The marking on U4 was not read: the owner chose not to open the board
([#190](https://github.com/pvyleta/gaggimate/issues/190)). The controller env builds `ADSAdc` for the 12-bit chip
(`-DGM_ADC_ADS1015`, [ADR 7](../adr/0007-patch-adsadc-for-the-ads1015-behind.md)) and samples AIN0 alone, at 500 SPS,
over `Wire1` at 400 kHz ([gaggimate.md section 6.2](../architecture/gaggimate.md#62-the-pressure-adc)). A stuck bus is
clocked free, and a stale reading holds pressure targets off and ends a shot (T-72, hazard log H-09).

The transducer is the 0 to 1.2 MPa (12 bar) part of Gaggiuino's parts list, supplied with 5 V, with a 0.5 to 4.5 V
output (L-154). Its range is a setting in GaggiMate, set to 12 bar on the owner's machine
([#196](https://github.com/pvyleta/gaggimate/issues/196), [modded-classic.md](modded-classic.md)). With no divider, its
4.5 V reaches AIN0 directly, inside the ADC's +/-6.144 V range at the gain `ADSAdc` uses (DERIVED).

### 7.3 The brew and steam switches

J7 takes the machine's brew rocker on PC14 and its steam rocker on PC15, against GND on pin 1. The rockers are rewired
as dry contacts, and the board has no pull-ups for them; the controller reads them with the processor's internal
pull-ups (`INPUT_PULLUP` in `DigitalInput`; L-123,
[gaggimate.md section 6.5](../architecture/gaggimate.md#65-thermocouple-switches-and-scale)). The owner's rockers latch
([gaggia-classic.md](gaggia-classic.md)); the module's switch resync keeps a rocker left on from starting the machine
after a restart (hazard log H-08).

### 7.4 The scale connector J8

J8 is for two HX711 load-cell amplifiers on a shared clock, PB0, with data on PB8 and PB9 (legacy Gaggiuino uses the
same pins, L-040). Nothing is fitted on the owner's machine (L-003). The controller always starts its hardware scale on
these pins and disables it when no HX711 answers (L-140). Keep its pins in the config: `HardwareScale` does not treat
pin 0 as unused, and on the BlackPill digital pin 0 is PA0, the zero-cross input (L-140).

## 8. The controller's pin map

### 8.1 The map

The pin map of `GAGGIUINO_V3_STM32`, checked row by row against `ControllerConfig.h`, `GaggiuinoV3Outputs.h` and
`fork/platformio.ini` (VERIFIED, code) and against the schematic (sections 2 to 7). It agrees with the legacy Gaggiuino
`pindef.h` (L-040), and the controller has run with it on the owner's machine in daily use since 2026-12-07 (BENCH).

| Signal | STM32 pin | BlackPill header pin | Connector | Config field | Legacy Gaggiuino |
|---|---|---|---|---|---|
| Heater, SSR1 | PA15 | P1 10 | J9 | `heaterPin` | heater relay PA15 |
| SSR2 (grinder relay) | PA8 | P1 5 | J9 | `altPin` | not in `pindef.h` (README: SSR2) |
| Pump, triac drive | PA1 | P2 14 | J12 (via the triac) | `pumpPin` | dimmer PA1 |
| Zero-cross sense | PA0 | P2 15 | none | `pumpSensePin` | ZC PA0 |
| Valve SSR | PC13 | P2 19 | J13 (via K1) | `valvePin` | valve PC13 |
| ADC I2C SCL / SDA | PB6 / PB7 | P1 14 / P1 15 | U4, J6 sensor | `pressureScl` / `pressureSda` | I2C1 |
| MAX31855 SCK / MISO / CS | PA5 / PB4 / PA6 | P2 10 / P1 12 / P2 9 | J4 | `maxSckPin` / `maxMisoPin` / `maxCsPin` | PA5 / PB4 / PA6 |
| Brew switch | PC14 | P2 18 | J7 pin 3 | `brewButtonPin` | brew PC14 |
| Steam switch | PC15 | P2 17 | J7 pin 2 | `steamButtonPin` | steam PC15 |
| Scale CLK / D1 / D2 (nothing fitted; keep, section 7.4) | PB0 / PB8 / PB9 | P2 7 / P1 16 / P1 17 | J8 pins 2, 1, 5 | `scaleClkPin` / `scaleDat0Pin` / `scaleDat1Pin` | HX711 PB0 / PB8 / PB9 |
| Display link RX / TX (USART2) | PA3 / PA2 | P2 12 / P2 13 | J1 pins 2 / 3 | `ext4Pin` / `ext5Pin` | Nextion on USART2 |
| Fault blink | PB1 | P2 6 | none (spare net) | `-DLED_BUILTIN=PB1` in the env | none |
| Log | PA11 / PA12 (USB) | BlackPill USB-C | none | USB CDC | none |

### 8.2 Where the pins are defined

- **`lib/GaggiMateController/src/GaggiuinoV3Outputs.h`** names the four outputs once, with the level that switches each
  on, as compile-time constants in flash: `GAGGIUINO_V3_HEATER` `{PA15, 1}`, `GAGGIUINO_V3_ALT` `{PA8, 1}`,
  `GAGGIUINO_V3_PUMP` `{PA1, 1}` and `GAGGIUINO_V3_VALVE` `{PC13, 1}`, and the list `GAGGIUINO_V3_OUTPUTS`. The config,
  `setup()` in `src/controller/main.cpp` and the fail-safe (`fork/stm32/lib/runtime/src/gm_failsafe.cpp`) all take
  their pins from it; the fail-safe cannot use the config object, which is built at run time in RAM. A `static_assert`
  keeps the heater's and the pump's on level at 1, because `Heater::writeOutput` and PSM switch on with HIGH whatever
  the table says.
- **`fork/stm32/lib/boot/src/gm_boot_outputs.h`** is the bootloader's copy of the same four outputs as GPIO port and pin
  numbers, since the bootloader has no Arduino pin names. The host test `test/fork/test_slots_logic` keeps the two equal.
- **`lib/GaggiMateController/src/ControllerConfig.h`** defines `GAGGIUINO_V3_STM32`, named "Gaggiuino PCB v3 (STM32F411
  BlackPill)", inside `#ifdef GAGGIUINO_V3`; built with `GAGGIUINO_V3` but without `GM_PLATFORM_STM32`, the header stops
  with `#error`. Besides the pins of section 8.1, it sets the capabilities `dimming` and `pressure` (no dual boiler, no
  SSR pump, no LED, no ToF), `adcRates = {500, 0, 0, 0}` (AIN0 only), `pressureControlRate = PressureControlRate::Hz60`,
  and `autodetectValue = 7`, which this build never reads (section 9). `sunriseSclPin` and `sunriseSdaPin` are 0, so the
  4-pin peripheral port for GaggiMate's LED controller and ToF sensor is off, and `ext1Pin` to `ext3Pin` are 0.
- **`fork/platformio.ini`** sets `-DLED_BUILTIN=PB1` (section 3.1), `-DENABLE_HWSERIAL2` for J1 and `-DGM_ADC_ADS1015`.
- A pin field of 0 means "unused" only where the code tests it against 0; on the BlackPill digital pin 0 is PA0, the
  zero-cross input. Check the code before setting a pin to 0 (L-140).
- The BlackPill simulator wires its models to the same pins (`fork/sim-stm32/gaggiuino_v3_sensors.repl`,
  `gaggiuino_v3_plant.repl`).

### 8.3 What is left unused

J5 (PB15), J27 (USART1 on PA9 and PA10), J2 beyond the I2C1 bus it shares with the ADC, I2C2 (PB10, PB3), SPI1's MOSI
(PA7) and NSS (PA4), and the other spare nets of section 3.3.

## 9. The boot-time hardware check

The V3 has no GaggiMate ID divider, so the V3 build skips upstream's board detection: `detectBoard()` takes
`GAGGIUINO_V3_STM32` directly ([ADR 8](../adr/0008-skip-board-detection-in-the-gaggiuino.md)) and checks the hardware
instead of reading an ID. `verifyGaggiuinoV3Hardware()` (`lib/GaggiMateController/src/GaggiuinoV3Check.cpp`, with its
decisions in `BoardCheck.h` and the host test `test/fork/test_board_check`) runs two checks, logs each result, and
passes only if both pass:

- **The thermocouple amplifier.** Three frames from the MAX31855 on the software-SPI pins, 120 ms apart. Each frame must
  be well formed: not all zeros or all ones, the reserved bits D17 and D3 zero, and the fault bit D16 set exactly when one
  of D2 to D0 is. The cold junction must lie between -40 and 125 C and vary by no more than 1 C across the frames. An
  open or shorted thermocouple still passes: this checks the chip, not the sensor.
- **The ADC.** It starts `Wire1` on the pressure pins at the driver's 400 kHz, looks for a chip at 0x48, and times one
  single-shot conversion at data-rate code 0: 4 to 30 ms is an ADS1015 (128 SPS, about 7.8 ms), 90 to 250 ms an ADS1115
  (8 SPS, about 125 ms), and it gives up after 300 ms. It passes only if the chip is the one the build drives (the
  `AdsChip` type of `ADSAdc.h`), then ends the bus for `ADSAdc` to start again.

The check only reads; the four outputs are already off by then (section 4.3). It does not look at the zero-cross, the
switches or the outputs. `detectBoard()` tries three times, 500 ms apart. If every try fails, it logs that the hardware
does not match, waits 5 s and restarts the chip, and the next start does the same, so a failing board restarts for ever
with its outputs off. On the owner's board the check passes (BENCH, L-155).

**Decided to go.** [ADR 30](../adr/0030-remove-the-boot-time-hardware-check.md) (2026-12-10) removes the check, in
[#238](https://github.com/pvyleta/gaggimate/issues/238): it adds no safety. A dead amplifier makes every read fail, so
the sensor-error cut-off latches within about 3 s and the heater never comes on; a dead ADC is caught by the
stale-pressure stop (T-72). The check turns either into a restart loop instead. Until #238 merges, the code is as
described above. The fixed configuration of ADR 8 stays.

## 10. The legacy Gaggiuino firmware

### 10.1 What the board was designed to run

The board was designed for Gaggiuino's STM32 firmware, whose public source is the `release/stm32-blackpill` branch of
`Zer0-bit/gaggiuino` (`gg-legacy` at `bddc57a`, [sources.md](sources.md)). Read there:

- **Pins** (`src/pindef.h`): zero-cross PA0, dimmer PA1, heater relay PA15, brew PC14, steam PC15, valve PC13,
  thermocouple SPI PA5, PB4 and PA6, HX711 PB0, PB8 and PB9, the Nextion screen on USART2 and an ESP on USART1. They
  agree with the schematic and with the fork's config (section 8; L-040).
- **SSR2.** `pindef.h` never assigns PA8; its only mention is that USB CDC "takes PA8". The second relay's pins exist
  only under `PCBV2` (PB12, PB13). So legacy Gaggiuino switched nothing on SSR2 (L-154).
- **ADC.** The `SINGLE_BOARD` build instantiates `ADS1015 ADS(0x48)`, the other builds an `ADS1115`
  (`src/peripherals/pressure_sensor.cpp:9-13`), so the V3 is expected to carry an ADS1015 (L-041).
- **Pressure.** The conversion is hard-coded for a 0 to 1.2 MPa (12 bar) transducer with a 0.5 to 4.5 V output
  (`SINGLE_BOARD`: `(ADS.getValue() - 166) / 111.11`, `src/peripherals/pressure_sensor.cpp:25-42`), with no setting.
  The official parts list names "Pressure sensor 0-1.2Mpa" (`GAGGIUINO/gaggiuino.github.io`, `docs/README.md:194`)
  (L-154).
- **Pump.** The zero-cross edge is `FALLING`, and the pump is `PSM pump(zcPin, dimmerPin, 100, FALLING, 1, 6)`
  (`src/peripherals/pump.h:8`, `pump.cpp:8`; L-042). GaggiMate uses the same edge, with 4 as the last argument
  ([gaggimate.md section 6.4](../architecture/gaggimate.md#64-pump-dimming)).

Its safety stops (a reading of 0 C or below or of 170 C or more, the steam timeout, the valve opened at idle, a 5 s
hardware watchdog) are compared with GaggiMate's in modded-classic.md,
[What the install changes for safety](modded-classic.md#3-what-the-install-changes-for-safety).

### 10.2 Gen 3 and the source

Before GaggiMate, the owner's board ran Gaggiuino's current firmware, the closed-source "Gen 3", with a headless ESP32
module on J1 (L-134, L-135). Everything in section 10.1 comes from the legacy source and is not checked against Gen 3
(L-154).

The `main` branch of the Gaggiuino repository holds only `README.md`, `LICENSE`, CI config and a logo; it points to
Releases for binaries and to the legacy branch for source (`gg-main` tree, 12 entries; L-043). A Hackaday article says
the newest Gaggiuino has no public source (UNVERIFIED, a search snippet, L-044; consistent with L-043). Going back to
Gaggiuino is in [rollback.md](../runbooks/rollback.md).
