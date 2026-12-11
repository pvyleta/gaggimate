---
title: Going back to Gaggiuino
---

# Going back to Gaggiuino

Nothing in the wiring changed, so going back means flashing Gaggiuino's firmware on both boards again. Always change
both: Gaggiuino's firmware on one board cannot talk to GaggiMate's on the other.

With the machine **unplugged at the wall**:

1. **BlackPill:** flash a current Gaggiuino STM32 release as
   [Gaggiuino's guide](https://gaggiuino.github.io/) describes. It writes from the start of the flash, so it also
   replaces the fork's bootloader. Over the ST-Link from this guide, a full erase first is the safe way:
   `openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "init; reset halt; stm32f4x mass_erase 0; flash write_image <gaggiuino>.bin 0x08000000 bin; verify_image <gaggiuino>.bin 0x08000000 bin; reset run; shutdown"`.
2. **ESP32-S3 module:** install Gaggiuino's headless image again with the third-party
   [gaggiuino-esp32-loader](https://github.com/a4vgx7b2M/gaggiuino-esp32-loader) (not affiliated with Gaggiuino), then
   enter your Wi-Fi again.

Your GaggiMate profiles and shots stay on the module only until step 2 erases it; export what you want to keep first.

[Back to the install guide](./)
