#ifndef NANOPBCOMM_UART_OTA_REFUSAL_H
#define NANOPBCOMM_UART_OTA_REFUSAL_H

#include "UartOta.h"

// STM32 build only (UartOtaReceiver.cpp, GM_PLATFORM_STM32): a controller that cannot take firmware. There is no second flash
// bank and no bootloader on the F411, so the Update stand-in (ports/stm32/stm32_compat/src/Update.h) refuses every update.
// This is what UartOtaReceiver answered there, request by request, with its worker task, queue and state removed: the display's
// UartOtaSender sees the same status and value as before and ends the update cleanly ("Controller refused the update") instead of
// waiting for an answer that never comes. Pure, so it is tested on the PC (test/test_uart_ota_refusal).
namespace gm_uart_ota {

// Update.getError() of the stand-in; the value field of a BEGIN_FAILED answer.
constexpr uint32_t REFUSED_UPDATE_ERROR = 1;

// Write the answer to `request` into `out` (RESPONSE_LEN bytes) and return its length, or 0 if the receiver stayed silent:
//   BEGIN, long enough   -> BEGIN_FAILED, value REFUSED_UPDATE_ERROR (Update.begin() failed, whatever the size)
//   BEGIN, too short     -> MALFORMED, value 0
//   DATA, END            -> BAD_STATE, value 0 (no update is running, nothing has been written)
//   ABORT                -> OK, value 0
//   anything else, an empty request or one longer than a DATA frame -> no answer
inline size_t refusalResponse(const uint8_t *request, size_t length, uint8_t out[RESPONSE_LEN]) {
    if (request == nullptr || length == 0 || length > DATA_HEADER_LEN + CHUNK_SIZE)
        return 0;
    uint8_t cmd = request[0];
    uint8_t status = STATUS_OK;
    uint32_t value = 0;
    switch (cmd) {
    case CMD_BEGIN:
        if (length < BEGIN_LEN) {
            status = STATUS_MALFORMED;
        } else {
            status = STATUS_BEGIN_FAILED;
            value = REFUSED_UPDATE_ERROR;
        }
        break;
    case CMD_DATA:
    case CMD_END:
        status = STATUS_BAD_STATE;
        break;
    case CMD_ABORT:
        break;
    default:
        return 0;
    }
    out[0] = cmd | RESPONSE_FLAG;
    out[1] = status;
    putU32(out + 2, value);
    return RESPONSE_LEN;
}

} // namespace gm_uart_ota

#endif // NANOPBCOMM_UART_OTA_REFUSAL_H
