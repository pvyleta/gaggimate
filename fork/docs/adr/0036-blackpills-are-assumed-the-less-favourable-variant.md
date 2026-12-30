# 36. BlackPills are assumed to be the less favourable variant

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Owner (#255)

## Context

BlackPills differ from maker to maker: an LED on PC13 or none, its colour and resistor, buttons on PA0 and NRST. On the
Gaggiuino V3, PC13 is the valve's pin, and an LED from 3V3 to PC13 pulls the pin up while it floats after a reset. With a
blue LED, as on WeAct's boards, the pin stays below the valve stage's threshold; with a red, yellow or green one it can
go above it ([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) sections 3.1 and 4.3). Whether the owner's board
has an LED was never checked. The owner's words, 2026-12-10: "i would like the code to work even for others with
different blackpills. so let's assume the worse case, the less favourable one when making any statements, adn lets make
thecode work wiht either way - perhaps the one varaint lacks some features, but we want that to be documented and
understood."

## Decision

**Where a part on the BlackPill matters, the docs and the firmware assume the less favourable variant, and the firmware
runs on every variant it supports. What a variant cannot do is written down, not left to a check of the owner's board.**

For PC13 this means: every BlackPill is taken to have an LED there that can open the valve while the pin floats. Every
controller image drives the outputs off in its first call after a reset (`SystemInit()`), as the bootloader does, so the
pins float for microseconds whether or not the bootloader is flashed.

## Consequences

The owner's board no longer needs a look for #255. A board with an LED on PC13 needs one thing that a board without one
does not: flashing over a cable, and anything else that holds the chip in reset or in the ROM bootloader, with the
machine unplugged at the wall, which the rules asked for anyway (H-04 in the [hazard log](../safety/hazard-log.md);
since [ADR 57](0057-agents-install-firmware-without-asking.md) that is the owner's call on the owner's machine). The
supported variants are listed in [gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) section 3.1: an STM32F411CE
with a 25 MHz crystal, and an LED on PC13 that draws 3 mA or less from it.
