// STM32 build only (GM_PLATFORM_STM32): the refusing UartOtaReceiver, see UartOtaReceiver.h. scripts/stm32_sources.py leaves out
// UartOtaReceiver.cpp, the full receiver, from that build; every other build compiles this file to nothing. The full receiver's
// source stays untouched, so the ESP32 binaries are byte-identical (a log call's line number is part of its machine code).
#ifdef GM_PLATFORM_STM32

#include "UartOtaReceiver.h"
#include "UartOtaRefusal.h"
#include <esp_log.h>

using namespace gm_uart_ota;

void UartOtaReceiver::begin() {
    _transport.onChannelData(UartTransport::CHANNEL_OTA, [this](const uint8_t *data, size_t length) {
        uint8_t out[RESPONSE_LEN];
        const size_t outLength = refusalResponse(data, length, out);
        if (outLength == 0)
            return;
        if (data[0] == CMD_BEGIN)
            ESP_LOGW(LOG_TAG, "Firmware update refused: not supported on the STM32 build");
        _transport.sendOn(UartTransport::CHANNEL_OTA, out, outLength);
    });
}

#endif // GM_PLATFORM_STM32
