# Overview: two boards, one link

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
