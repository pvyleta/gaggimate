# The Gaggiuino PCB v3 and its BlackPill

## 2. Gaggiuino GaggiaBoard V3 (unchanged hardware)

### 2.1 Identity and revision

Facts: under *Facts from the ledger* below, those of the former ledger's section 2.1.

### 2.2 Parts on the board

Facts: under *Facts from the ledger* below, those of the former ledger's section 2.2.

### 2.3 Connectors

| Connector | Pins (as drawn) | Status |
|---|---|---|
| J1 (JST, 4 pin) | 1 = 5 V, 2 = UART2_RX (PA3), 3 = UART2_TX (PA2), 4 = GND. Intended for the Nextion; the headless module uses it now (L-134, L-135). | VERIFIED |
| J2 (Qwiic) | 1 = GND, 2 = 3.3 V, 3 = SDA, 4 = SCL (I2C1). | VERIFIED |
| J4 (3.5 mm) | 1 = T-, 2 = T+. | VERIFIED |
| J5 (JST, 2 pin) | 1 = GND, 2 = PB15. | VERIFIED |
| J6 (JST, 3 pin) | 1 = 5 V, 2 = GND, 3 = pressure signal to ADC AIN0. | VERIFIED |
| J7 (JST, 3 pin) | 1 = GND, 2 = PC15 (steam), 3 = PC14 (brew). | VERIFIED |
| J8 (JST, 5 pin) | 1 = PB8, 2 = PB0, 3 = GND, 4 = 5 V, 5 = PB9. Scale CLK is PB0. | VERIFIED |
| J9 (JST, 3 pin) | 1 = GND, 2 and 3 = switched 5 V (SSR outputs). | VERIFIED |
| J10, J11 | Mains in. | VERIFIED |
| J12, J13 | Pump and 3-way valve (mains side). | VERIFIED |
| J27 (JST, 6 pin) | 1 = 3.3 V, 2 = UART1_RX (PA10), 3 = UART1_TX (PA9), 4 = GND, 5 = NRST, 6 = BOOT1 (PB2). | VERIFIED |

### 2.4 BlackPill header map

From the `BLACKPILL` device in the schematic library. `P1` is one 1x20 header,
`P2` the other. The numbers match the usual WeAct BlackPill pinout.

| Header | Pins 1 to 20 |
|---|---|
| P1 | 1 PB12, 2 PB13, 3 PB14, 4 PB15, 5 PA8, 6 PA9, 7 PA10, 8 PA11, 9 PA12, 10 PA15, 11 PB3, 12 PB4, 13 PB5, 14 PB6, 15 PB7, 16 PB8, 17 PB9, 18 5V, 19 GND, 20 3V3 |
| P2 | 1 5V, 2 GND, 3 3V3, 4 PB10, 5 PB2, 6 PB1, 7 PB0, 8 PA7, 9 PA6, 10 PA5, 11 PA4, 12 PA3, 13 PA2, 14 PA1, 15 PA0, 16 NRST, 17 PC15, 18 PC14, 19 PC13, 20 VB |

Status: VERIFIED against the schematic. The BlackPill in the socket keeps these pins, so the
firmware uses the STM32 pin names directly (section 8).

### 2.5 Power and isolation

Facts: under *Facts from the ledger* below, those of the former ledger's section 2.5.

## 3. Legacy Gaggiuino firmware (what the board was designed to run)

Facts: under *Facts from the ledger* below, those of the former ledger's section 3.

## 8. Controller pin map (`GAGGIUINO_V3_STM32`)

The firmware uses the board's own STM32 pins, so the map is the schematic read straight
across. DERIVED from sections 2.2 to 2.4; it agrees with the legacy Gaggiuino `pindef.h`
(L-040), the firmware this board was designed for.

| Signal | STM32 pin (V3 net) | BlackPill header pin | Connector | Config field | Legacy Gaggiuino |
|---|---|---|---|---|---|
| Heater SSR1 | PA15 | P1 10 | J9 | `heaterPin` | heater relay PA15 |
| SSR2 (grinder relay) | PA8 | P1 5 | J9 | `altPin` | not in `pindef.h` (README: SSR2) |
| Pump triac drive | PA1 | P2 14 | J12 (via triac) | `pumpPin` | dimmer PA1 |
| Zero-cross sense | PA0 | P2 15 | none | `pumpSensePin` | ZC PA0 |
| Valve SSR | PC13 | P2 19 | J13 (via K1) | `valvePin` | valve PC13 |
| ADC I2C SCL / SDA | PB6 / PB7 | P1 14 / P1 15 | U4, J6 sensor | `pressureScl` / `pressureSda` | I2C1 |
| MAX31855 SCK / MISO / CS | PA5 / PB4 / PA6 | P2 10 / P1 12 / P2 9 | J4 | `maxSckPin` / `maxMisoPin` / `maxCsPin` | PA5 / PB4 / PA6 |
| Brew switch | PC14 | P2 18 | J7 pin 3 | `brewButtonPin` | brew PC14 |
| Steam switch | PC15 | P2 17 | J7 pin 2 | `steamButtonPin` | steam PC15 |
| Scale CLK / D1 / D2 (nothing fitted; keep, L-140) | PB0 / PB8 / PB9 | P2 7 / P1 16 / P1 17 | J8 pins 2, 1, 5 | `scaleClkPin` / `scaleDat0Pin` / `scaleDat1Pin` | HX711 PB0 / PB8 / PB9 |
| Display link RX / TX | PA3 / PA2 | P2 12 / P2 13 | J1 pins 2 / 3 | `ext4Pin` / `ext5Pin` (USART2) | Nextion on USART2 |
| Fault blink | PB1 | P2 6 | none (spare net) | `LED_BUILTIN` override | none |
| Log | USB-C on the BlackPill (CDC) | | | | |

Not used: J5 (PB15), J27 (USART1), the Qwiic bus beyond the shared I2C1, I2C2, SPI MOSI (PA7).

## Facts from the ledger

Each under its former ledger ID, as recorded.

### L-001

- **Section:** 2.1 Identity and revision
- **Status:** VERIFIED (schematic), UNVERIFIED (PCBWay)

The V3 schematic has a `BLACKPILL` part (U1) in a socket, not an onboard STM32. The PCBWay listing also asks for two 1x20 2.54 mm female headers for U1.

**Source:** `ch:Hardware/GaggiaBoard_V3/EAGLE/GaggiaBoard_V3.sch`

### L-002

- **Section:** 2.1 Identity and revision
- **Status:** UNVERIFIED (listings), VERIFIED (V4 README)

Community listings say PCB v3.1 and v4 have the STM32 soldered on and are not drop-in with v3. The V4 README mentions USB-C (J15) and SWD (J27).

**Source:** `ch:Hardware/GaggiaBoard_V4/README.md`

### L-003

- **Section:** 2.1 Identity and revision
- **Status:** VERIFIED (user statement)

The owner confirmed (2026-12-05) their board is the official socketed-BlackPill v3. Its BlackPill is an STM32F411 BlackPill from the official Gaggiuino distribution of the PCB v3 era, which the owner calls "Gen 2" (2026-12-06). The owner has no hardware scale, no ToF distance sensor and no LED controller (2026-12-06).

**Source:** Conversation

### L-004

- **Section:** 2.1 Identity and revision
- **Status:** VERIFIED

The V3 README is marked "WIP". The real board may differ from the Eagle file in small ways.

**Source:** `ch:Hardware/GaggiaBoard_V3/README.md`

### L-010

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

U1 BlackPill (STM32F411), U2 MAX31855K thermocouple amplifier, U4 ADC drawn as `ADC_ADS1015`, U5 TXS0102 level shifter, IC1 LD117AS33 (3.3 V regulator), PSU1 IRM-10-5 (AC-DC 5 V module).

**Source:** `ch:...GaggiaBoard_V3.sch` parts list

### L-011

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

Pump drive: OK2 MOC3021M optotriac into TR1 Z0107MN triac, snubber R13 (220 R) + C5 (10 nF). Optotriac LED is fed from PA1 through R1 (470 R).

**Source:** `.sch` nets `N$39`, `N$8`, `N$9`, `PUMP_P`

### L-012

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

Valve drive: PC13 to R4 (10 k) to a T1/T2 NPN pair to the input LED of K1 (AQH-type AC SSR). K1 switches `AC_P` to J13 pin 1.

**Source:** `.sch` nets `PC13`, `N$14`, `N$12`, `N$11`, `N$13`, `3WAY`

### L-013

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

SSR outputs (J9): PA15 and PA8 each go through a 10 k base resistor (R34, R33) into a dual NPN (Q12), which pulls the gates of a dual P-FET (Q11) low. Q11 switches 5 V to J9 pins 2 and 3 (pin 1 is GND). The gates have 120 k pull-ups to 5 V (R31, R32).

**Source:** `.sch` nets `N$46`..`N$49`, `N$10`, `N$6`

### L-014

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED (README), UNVERIFIED (pin order)

The README maps PA15 to SSR1 and PA8 to SSR2. Which of J9 pins 2 and 3 is which was not resolved from the netlist.

**Source:** `ch:...V3/README.md`

### L-016

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

ADC: ADDR tied to GND (address 0x48). AIN1 to AIN3 tied to GND. AIN0 is the pressure input from J6 pin 3, with no divider. VDD is 5 V.

**Source:** `.sch` nets `GND`, `PRESSURE`, `5V`

### L-017

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

I2C1 (PB6 SCL, PB7 SDA) has 10 k pull-ups to 3.3 V (R23, R24), a Qwiic connector (J2) on the 3.3 V side, and a TXS0102 translating to the 5 V side where the ADC sits.

**Source:** `.sch` nets `I2C1_SCL`, `I2C1_SDA`, `N$22`, `N$38`

### L-018

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

MAX31855: VCC 3.3 V, CS = PA6, SCK = PA5, MISO = PB4. Thermocouple connector J4: pin 1 = T-, pin 2 = T+ (each through a ferrite bead).

**Source:** `.sch` nets `SPI1_*`, `PA6`, `N$3`, `N$4`, `N$26`, `N$5`

### L-019

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED

Nets that only reach BlackPill pins (spare): PB1, PB5, PB12, PB13, PB14, PA4 (SPI1_NSS), PA7 (SPI1_MOSI), PB10 and PB3 (I2C2). PA11 and PA12 have no net in V3.

**Source:** `.sch` nets list

### L-030

- **Section:** 2.5 Power and isolation
- **Status:** VERIFIED

5 V comes from PSU1 (IRM-10-5). IC1 (LD117AS33, 800 mA class) makes the 3.3 V rail. The BlackPill's own 3V3 header pins are wired to that same rail.

**Source:** `.sch` nets `3V3`, `5V`

### L-031

- **Section:** 2.5 Power and isolation
- **Status:** VERIFIED (optocouplers), UNVERIFIED (PSU isolation: check the datasheet)

The mains-referenced circuits (zero-cross, pump triac, valve SSR) reach the MCU side through optocouplers (OK1, OK2) or an SSR (K1). The IRM-10-5 is believed to be an isolated module.

**Source:** `.sch` parts list

### L-032

- **Section:** 2.5 Power and isolation
- **Status:** VERIFIED

Heater, steam and valve outputs default to off when their MCU pin floats: PA15, PA8 and PC13 have 3.3 kohm pull-downs (R6, R7, R9) and the P-FET gates are pulled up. PA1 (pump) has no pull-down.

**Source:** `.sch` nets `PA15`, `PA8`, `PC13`, `PA1`

### L-040

- **Section:** 3. Legacy Gaggiuino firmware (what the board was designed to run)
- **Status:** VERIFIED

Pins: ZC PA0, dimmer PA1, heater relay PA15, brew PC14, steam PC15, valve PC13, thermocouple SPI PA5/PB4/PA6, HX711 PB0/PB8/PB9, Nextion on USART2, ESP on USART1. These agree with the schematic and with the GaggiMate config for this board (section 8).

**Source:** `gg-legacy:src/pindef.h`

### L-041

- **Section:** 3. Legacy Gaggiuino firmware (what the board was designed to run)
- **Status:** VERIFIED

The `SINGLE_BOARD` build instantiates `ADS1015 ADS(0x48)`. Other builds use `ADS1115`. So the V3 board is expected to carry an ADS1015.

**Source:** `gg-legacy:src/peripherals/pressure_sensor.cpp:9-13`

### L-042

- **Section:** 3. Legacy Gaggiuino firmware (what the board was designed to run)
- **Status:** VERIFIED

Zero-cross edge is `FALLING`. Pump uses `PSM pump(zcPin, dimmerPin, 100, FALLING, 1, 6)`.

**Source:** `gg-legacy:src/peripherals/pump.h:8`, `pump.cpp:8`

### L-043

- **Section:** 3. Legacy Gaggiuino firmware (what the board was designed to run)
- **Status:** VERIFIED

The `main` branch of the Gaggiuino repo holds only `README.md`, `LICENSE`, CI config and a logo. It points to Releases for binaries and to the legacy branch for source.

**Source:** `gg-main` tree (12 entries)

### L-044

- **Section:** 3. Legacy Gaggiuino firmware (what the board was designed to run)
- **Status:** UNVERIFIED

A Hackaday article says the newest Gaggiuino has no public source. Consistent with L-043 but not independently checked.

**Source:** Search snippet

### L-154

- **Section:** 3. Legacy Gaggiuino firmware (what the board was designed to run)
- **Status:** VERIFIED (legacy source, docs BOM), UNVERIFIED (Gen 3)

Read on 2026-12-06 for T-10. The pressure conversion is hard-coded for a **0 to 1.2 MPa (12 bar)** transducer with a 0.5 to 4.5 V output (`SINGLE_BOARD`: `(ADS.getValue() - 166) / 111.11`); there is no setting for it. The official BOM lists "Pressure sensor 0-1.2Mpa". `pindef.h` never assigns PA8 (J9 SSR2); its only mention is that USB CDC "takes PA8". The second-relay pins exist only under `PCBV2` (PB12, PB13). So legacy Gaggiuino switched nothing on SSR2. The owner runs the closed-source Gen 3 (L-134, L-135), so neither fact is checked for the firmware actually installed.

**Source:** `gg-legacy:src/peripherals/pressure_sensor.cpp:25-42`, `src/pindef.h`; `GAGGIUINO/gaggiuino.github.io` `docs/README.md:194`
