#pragma once
// A slot header as the INFO answer reports it (fork/docs/STM32-PORT.md 13.6). Shared by the bootloader's receiver
// (gm_boot_receiver_logic.h) and the application's answer (fork/stm32/lib/runtime/src/gm_slots.cpp), so both ends describe the slots
// the same way. Pure: test/fork/test_boot_receiver.
//
// The wire format lives with the rest of the UART update protocol in lib/NanoPbComm, because the module reads it too. Every
// build that compiles this header has lib/NanoPbComm/src on its include path: the controller's through the NanoPbComm library,
// the bootloader's and the host tests' through platformio.ini.
#include "gm_slots_logic.h"
#include <uart/UartOtaSlots.h>

namespace gm_slots {

// What INFO says about one slot. `header` is the slot's first word; `state` is slotState() with the validity the caller
// checked (header, vector table and image CRC). An invalid slot reports nothing but that it is invalid.
inline gm_uart_ota::SlotInfo slotInfo(const uint32_t *header, const SlotState &state) {
    gm_uart_ota::SlotInfo info;
    if (!state.valid)
        return info;
    info.valid = true;
    info.confirmed = state.confirmed;
    info.rejected = state.rejected;
    if (state.rejected) {
        const uint32_t reason = header[H_REJECTED];
        info.rejectReason = static_cast<uint8_t>(reason <= 0xFFu ? reason : 0xFFu);
    }
    info.bootsUsed = state.bootsUsed;
    info.failures = state.failures;
    info.seq = state.seq;
    info.size = header[H_SIZE];
    for (uint8_t i = 0; i < MD5_WORDS; ++i)
        for (uint8_t j = 0; j < 4; ++j)
            info.md5[4 * i + j] = static_cast<uint8_t>(header[H_MD5 + i] >> (8 * j));
    for (uint8_t i = 0; i < VERSION_BYTES; ++i)
        info.version[i] = static_cast<char>(header[H_VERSION + i / 4] >> (8 * (i % 4)));
    info.version[VERSION_BYTES] = '\0';
    return info;
}

static_assert(VERSION_BYTES == gm_uart_ota::VERSION_LEN, "the INFO answer carries the whole version field");
static_assert(SLOT_COUNT == gm_uart_ota::SLOT_COUNT && NO_SLOT == gm_uart_ota::SLOT_NONE, "slot numbering differs");

} // namespace gm_slots
