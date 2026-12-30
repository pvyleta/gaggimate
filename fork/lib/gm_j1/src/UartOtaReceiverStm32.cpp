// The UartOtaReceiver of the STM32 builds (GM_PLATFORM_STM32); every other build compiles this file to nothing.
// fork/scripts/build/stm32_sources.py leaves the full receiver, UartOtaReceiver.cpp, out of the STM32 build: it writes the
// next OTA partition through Update, which one flash bank cannot do, and its task, queue and buffers cost about 9 KB of RAM
// (stm32-port.md 6.6). Upstream's header serves both. This one answers from the transport's thread and uses only the
// transport; isUpdating() stays false and the start callback never fires.
//
// controller-stm32-blackpill, with no bootloader, refuses every update (UartOtaRefusal.h). The slot builds (GM_STM32_SLOTS,
// firmware-update.md 7.1) answer INFO from the two slot headers and hand BEGIN and ACTIVATE to the bootloader: if the
// machine is idle, every output goes off and the controller resets into the bootloader without an answer, and the bootloader
// answers the module's retransmit. The application never erases or writes flash for an update.
#ifdef GM_PLATFORM_STM32

#include <esp_log.h>
#include <uart/UartOtaReceiver.h>
#ifdef GM_STM32_SLOTS
#include <UartOtaSlots.h>
#include <gm_slots.h>
#else
#include <UartOtaRefusal.h>
#endif

using namespace gm_uart_ota;

#ifdef GM_STM32_SLOTS

void UartOtaReceiver::begin() {
    _transport.onChannelData(UartTransport::CHANNEL_OTA, [this](const uint8_t *data, size_t length) {
        static uint8_t out[INFO_RESPONSE_LEN]; // the transport's task (GaggiMateServer) is the only caller
        switch (appAction(data, length, out)) {
        case AppAction::Ignore:
            return;
        case AppAction::Answer:
            _transport.sendOn(UartTransport::CHANNEL_OTA, out, RESPONSE_LEN);
            return;
        case AppAction::Info: {
            const size_t outLength = gm_slots_info(out, sizeof(out));
            if (outLength > 0)
                _transport.sendOn(UartTransport::CHANNEL_OTA, out, outLength);
            return;
        }
        case AppAction::EnterBootloader:
            if (gm_slots_prepare_update())
                gm_slots_enter_bootloader();
            ESP_LOGW(LOG_TAG, "Update request 0x%02x refused: the machine is not idle", data[0]);
            busyAnswer(data[0], out);
            _transport.sendOn(UartTransport::CHANNEL_OTA, out, RESPONSE_LEN);
            return;
        }
    });
}

#else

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

#endif // GM_STM32_SLOTS

#endif // GM_PLATFORM_STM32
