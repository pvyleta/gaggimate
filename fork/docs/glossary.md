# Glossary

## 9. Glossary

| Term | Meaning |
|---|---|
| BlackPill | STM32F411 dev board with two 1x20 headers (WeAct design; clones exist). The V3 board sockets one. |
| Headless | GaggiMate's display firmware without a screen: Wi-Fi, web UI, profiles. Gaggiuino has its own, incompatible headless firmware. |
| J1 | The board's 4-pin UART connector (5 V, RX, TX, GND), once for the Nextion, now for the headless module. |
| DFU | The STM32's ROM USB bootloader (BOOT0 held at reset). Not used on this machine: the owner has an ST-Link. |
| ST-Link, SWD | ST's debug probe and the two-wire debug port it drives; used to flash the BlackPill and to read its registers while it runs. |
| ZC | Zero-cross detector. Gives the firmware the mains phase for pump dimming. |
| PSM | Pulse skip modulation, the library used to dim a vibration pump with a triac. |
| SSR | Solid-state relay (heater, valve). |
| ADS1015 / ADS1115 | 12-bit and 16-bit I2C ADCs. Same pinout family, different firmware setup. |
| HX711 | Load-cell amplifier used for the scale. |
| N16R8 | ESP32-S3 module with 16 MB flash and 8 MB octal PSRAM. |
| `ControllerConfig` | GaggiMate's per-board struct of pins and capabilities. |
