# Overview: two boards, one link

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

## 2. Target architecture

```
  Gaggiuino PCB v3 (unchanged: triac pump, valve SSR, SSR outputs, zero-cross,
                    MAX31855, ADS1015 on I2C1, 5 V PSU)
     |
     |  BlackPill STM32F411 in its socket (unchanged)
     |    GaggiMate CONTROLLER firmware, STM32 port   env:controller-stm32-blackpill
     |    heater, pump, valve, sensors, safety logic; logs on the BlackPill's USB-C
     |
     |  J1, the existing cable: 5 V, TX, RX, GND
     |  USART2 (PA2/PA3) <-> GPIO18/GPIO17, 460800 baud, COBS + CRC-16
     v
  Generic ESP32-S3 N16R8 headless module (unchanged wiring, SD breakout on GPIO10..13)
       GaggiMate DISPLAY firmware, headless           env:display-headless-n16r8
       Wi-Fi, web UI, profiles, shot history; no screen
```

Evidence: L-100 to L-107 and L-136 (two firmwares, UART link, headless), L-134 and L-135
(the module and its wiring), L-137 (the STM32 build), section 8 of the ledger (pin map).
