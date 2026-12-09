// Unit tests: what the STM32 build without a bootloader answers to a firmware update request from the display over the UART
// link (lib/NanoPbComm/src/uart/UartOtaRefusal.h). The expected bytes are what the full UartOtaReceiver sent when its Update
// stand-in failed every begin(), so the display side (UartOtaSender) sees the same status and value and ends the update cleanly.
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_uart_ota_refusal.

#include <unity.h>

#include <initializer_list>
#include <string.h>

#include "../../../lib/NanoPbComm/src/uart/UartOtaRefusal.h"

using namespace gm_uart_ota;

void setUp() {}
void tearDown() {}

static void expectAnswer(const uint8_t *request, size_t length, uint8_t cmd, uint8_t status, uint32_t value) {
    uint8_t out[RESPONSE_LEN];
    memset(out, 0xee, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(RESPONSE_LEN, refusalResponse(request, length, out));
    TEST_ASSERT_EQUAL_UINT8(cmd | RESPONSE_FLAG, out[0]);
    TEST_ASSERT_EQUAL_UINT8(status, out[1]);
    TEST_ASSERT_EQUAL_UINT32(value, getU32(out + 2));
}

static void expectSilence(const uint8_t *request, size_t length) {
    uint8_t out[RESPONSE_LEN];
    memset(out, 0xee, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(0, refusalResponse(request, length, out));
    for (uint8_t byte : out)
        TEST_ASSERT_EQUAL_UINT8(0xee, byte); // nothing written when nothing is sent
}

void test_begin_is_refused_with_begin_failed_and_the_update_error() {
    uint8_t request[BEGIN_LEN] = {CMD_BEGIN};
    putU32(request + 1, 123456);
    expectAnswer(request, sizeof(request), CMD_BEGIN, STATUS_BEGIN_FAILED, 1);
    // The wire bytes the display's sender decodes: [0x81][2][1 0 0 0].
    uint8_t out[RESPONSE_LEN];
    refusalResponse(request, sizeof(request), out);
    const uint8_t wire[RESPONSE_LEN] = {0x81, 0x02, 0x01, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_MEMORY(wire, out, RESPONSE_LEN);
}

void test_begin_of_size_zero_is_refused_the_same_way() {
    uint8_t request[BEGIN_LEN] = {CMD_BEGIN}; // size 0, md5 0
    expectAnswer(request, sizeof(request), CMD_BEGIN, STATUS_BEGIN_FAILED, 1);
}

void test_begin_with_trailing_bytes_is_still_a_begin() {
    uint8_t request[BEGIN_LEN + 7] = {CMD_BEGIN};
    expectAnswer(request, sizeof(request), CMD_BEGIN, STATUS_BEGIN_FAILED, 1);
}

void test_short_begin_is_malformed() {
    uint8_t request[BEGIN_LEN] = {CMD_BEGIN};
    expectAnswer(request, BEGIN_LEN - 1, CMD_BEGIN, STATUS_MALFORMED, 0);
    expectAnswer(request, 1, CMD_BEGIN, STATUS_MALFORMED, 0);
}

void test_data_and_end_find_no_update_running() {
    uint8_t data[DATA_HEADER_LEN + CHUNK_SIZE] = {CMD_DATA};
    expectAnswer(data, sizeof(data), CMD_DATA, STATUS_BAD_STATE, 0);
    expectAnswer(data, DATA_HEADER_LEN, CMD_DATA, STATUS_BAD_STATE, 0);
    expectAnswer(data, 1, CMD_DATA, STATUS_BAD_STATE, 0);
    const uint8_t end[1] = {CMD_END};
    expectAnswer(end, 1, CMD_END, STATUS_BAD_STATE, 0);
}

void test_abort_is_acknowledged() {
    const uint8_t request[1] = {CMD_ABORT};
    expectAnswer(request, 1, CMD_ABORT, STATUS_OK, 0);
}

void test_unknown_commands_get_no_answer() {
    for (int cmd = 0; cmd < 256; ++cmd) {
        if (cmd >= CMD_BEGIN && cmd <= CMD_ABORT)
            continue;
        const uint8_t request[8] = {static_cast<uint8_t>(cmd)};
        expectSilence(request, sizeof(request));
    }
}

void test_empty_null_and_oversize_requests_get_no_answer() {
    uint8_t big[DATA_HEADER_LEN + CHUNK_SIZE + 1] = {CMD_DATA};
    expectSilence(big, 0);
    expectSilence(nullptr, 5);
    expectSilence(big, sizeof(big)); // one byte more than the largest DATA frame
    expectAnswer(big, sizeof(big) - 1, CMD_DATA, STATUS_BAD_STATE, 0);
}

void test_every_answer_carries_the_response_flag_and_never_ok_for_a_transfer() {
    // The display treats anything but STATUS_OK to BEGIN as a refusal; DATA and END must not look like progress either.
    for (uint8_t cmd : {CMD_BEGIN, CMD_DATA, CMD_END}) {
        uint8_t request[BEGIN_LEN] = {cmd};
        uint8_t out[RESPONSE_LEN];
        TEST_ASSERT_EQUAL_UINT32(RESPONSE_LEN, refusalResponse(request, sizeof(request), out));
        TEST_ASSERT_TRUE((out[0] & RESPONSE_FLAG) != 0);
        TEST_ASSERT_EQUAL_UINT8(cmd, out[0] & ~RESPONSE_FLAG);
        TEST_ASSERT_TRUE(out[1] != STATUS_OK);
    }
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_begin_is_refused_with_begin_failed_and_the_update_error);
    RUN_TEST(test_begin_of_size_zero_is_refused_the_same_way);
    RUN_TEST(test_begin_with_trailing_bytes_is_still_a_begin);
    RUN_TEST(test_short_begin_is_malformed);
    RUN_TEST(test_data_and_end_find_no_update_running);
    RUN_TEST(test_abort_is_acknowledged);
    RUN_TEST(test_unknown_commands_get_no_answer);
    RUN_TEST(test_empty_null_and_oversize_requests_get_no_answer);
    RUN_TEST(test_every_answer_carries_the_response_flag_and_never_ok_for_a_transfer);
    return UNITY_END();
}
