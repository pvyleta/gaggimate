# The ESP32-S3 N16R8 headless module

## 4. The owner's headless module (unchanged hardware)

Facts: under *Facts from the ledger* below, those of the former ledger's section 4.

## Facts from the ledger

Each under its former ledger ID, as recorded.

### L-134

- **Section:** 4. The owner's headless module (unchanged hardware)
- **Status:** VERIFIED (doc text, loader README text), UNVERIFIED (flash encryption claim, headless GPIOs, E177 internals), DERIVED (TX/RX roles)

Gaggiuino Gen 3 "headless" is an ESP32 module (official: the E177 PCB, "Headless E177 PCB & cable") that plugs into **J1 in place of the screen** with the same JST-PH cable, serves the web UI over Wi-Fi, and runs `ui-headless.bin` plus `ui-web.bin`. The docs say ESP32 systems "must be enabled by official suppliers" and warn that the blue and yellow wires of pre-made cables may be reversed from the schematics ("verify connection points, not just color"). A third-party loader README (not affiliated with Gaggiuino) says official modules have flash encryption keys burned in and will not boot an unencrypted image, that headless "should work on any ESP32-S3-N16R8 module", and lists the screen UART as **GPIO17 to PA3 and GPIO18 to PA2** (headless is "similar"; no headless pin table). That pairs GPIO17 with the STM32 RX, so 17 is the module's TX (DERIVED). Gaggiuino's ESP32 source is not public (L-043). The STM32 to ESP32 link is nanopb, but its framing and schema were not seen, so compatibility with GaggiMate's protocol (L-102) is assumed absent: both ends must be swapped together.

**Source:** <https://github.com/GAGGIUINO/gaggiuino.github.io> `docs/guides/interface-headless.md`, `guides-stm32/pcb-guide.md`, `guides-stm32/mcu-flashing.md`; <https://github.com/a4vgx7b2M/gaggiuino-esp32-loader>
