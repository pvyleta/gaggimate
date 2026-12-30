#ifndef HEADLESSDRIVER_H
#define HEADLESSDRIVER_H

#include "Driver.h"

// Defaults match the GaggiMate headless PCB. A module with fixed wiring overrides them per environment with -D flags
// (see env:display-headless-n16r8) instead of editing this file.
#ifndef GM_HEADLESS_SD_D0_PIN
#define GM_HEADLESS_SD_D0_PIN 39
#endif
#ifndef GM_HEADLESS_SD_CLK_PIN
#define GM_HEADLESS_SD_CLK_PIN 40
#endif
#ifndef GM_HEADLESS_SD_CMD_PIN
#define GM_HEADLESS_SD_CMD_PIN 41
#endif
#ifndef GM_HEADLESS_SD_D3_PIN
#define GM_HEADLESS_SD_D3_PIN 42
#endif
#ifndef GM_HEADLESS_UART_TX_PIN
#define GM_HEADLESS_UART_TX_PIN 43 // reaches the controller's ext4 (its RX)
#endif
#ifndef GM_HEADLESS_UART_RX_PIN
#define GM_HEADLESS_UART_RX_PIN 44 // reaches the controller's ext5 (its TX)
#endif

// Board support for the screenless display PCB: SD card slot and a UART link to the controller it plugs onto.
class HeadlessDriver : public Driver {
  public:
    bool isCompatible() override { return true; }
    void init() override;
    void setBrightness(int brightness) override { (void)brightness; }
    bool supportsSDCard() override { return true; }
    bool installSDCard() override;
    bool supportsUART() override { return true; }
    UartConf getUARTConf() override { return {UART_TX_PIN, UART_RX_PIN}; }

    static HeadlessDriver *getInstance() {
        if (instance == nullptr) {
            instance = new HeadlessDriver();
        }
        return instance;
    }

  private:
    static constexpr uint8_t SD_D0_PIN = GM_HEADLESS_SD_D0_PIN;
    static constexpr uint8_t SD_CLK_PIN = GM_HEADLESS_SD_CLK_PIN;
    static constexpr uint8_t SD_CMD_PIN = GM_HEADLESS_SD_CMD_PIN;
    static constexpr uint8_t SD_D3_PIN = GM_HEADLESS_SD_D3_PIN;
    static constexpr uint8_t UART_TX_PIN = GM_HEADLESS_UART_TX_PIN;
    static constexpr uint8_t UART_RX_PIN = GM_HEADLESS_UART_RX_PIN;

    static HeadlessDriver *instance;

    HeadlessDriver() = default;
};

#endif // HEADLESSDRIVER_H
