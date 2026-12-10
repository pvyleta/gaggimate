// Guard for the frozen path (firmware-update.md 10). The BlackPill's bootloader is written only over the ST-Link, so
// after an upstream merge the rebuilt module must still speak to the one already on the board. This suite compiles
// upstream's real UartTransport.cpp and compares what it puts on J1 with recorded bytes.
// Host-side: pio test -e native -f fork/test_frozen_link.
//
// IF THIS FAILS AFTER A MERGE, DO NOT JUST UPDATE THE BYTES. The board still speaks the recorded form. Either keep the
// recorded form in the fork, or plan one ST-Link flash of the bootloader and a slot build together with the module's
// changed firmware, and only then record the changed bytes, in the same commit.
//
// The recorded frames were computed by a separate implementation of COBS and CRC-16/CCITT-FALSE, not by the code under test.
#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

// What UartTransport takes from Arduino: a byte stream and a clock.
class Stream {
  public:
    std::deque<uint8_t> rx;
    std::vector<uint8_t> tx;
    int available() { return static_cast<int>(rx.size()); }
    int read() {
        if (rx.empty())
            return -1;
        const int byte = rx.front();
        rx.pop_front();
        return byte;
    }
    size_t write(const uint8_t *data, size_t length) {
        tx.insert(tx.end(), data, data + length);
        return length;
    }
};
static unsigned long fakeNow = 0;
unsigned long millis() { return fakeNow; }

#define GM_REMOTE_LOG // as the module and the slot builds compile the transport

#include "../../../lib/NanoPbComm/src/uart/UartOtaSlots.h"
#include "../../../lib/NanoPbComm/src/uart/UartTransport.cpp"
#include <gm_boot_link_logic.cpp> // the code under test, built into this test program
#include <gm_boot_link_logic.h>

using namespace gm_uart_ota;

// The numbers the board's bootloader was built with.
static_assert(gm_uart::DEFAULT_BAUD == 460800, "frozen path: baud rate");
static_assert(CHUNK_SIZE == 1024 && MD5_LEN == 16, "frozen path: chunk and MD5 size");
static_assert(BEGIN_LEN == 21 && DATA_HEADER_LEN == 5 && RESPONSE_LEN == 6, "frozen path: request and answer lengths");
static_assert(RESPONSE_FLAG == 0x80, "frozen path: answer flag");
static_assert(STATUS_OK == 0 && STATUS_BAD_STATE == 1 && STATUS_BEGIN_FAILED == 2 && STATUS_WRITE_FAILED == 3 &&
                  STATUS_BAD_OFFSET == 4 && STATUS_VERIFY_FAILED == 5 && STATUS_MALFORMED == 6,
              "frozen path: status codes");

// A command upstream adds changes no byte below, but it may take the number of INFO (0x05) or ACTIVATE (0x06). This switch
// stops the build when upstream's list of commands grows.
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
constexpr bool knownUpstreamCommand(Command command) {
    switch (command) {
    case CMD_BEGIN:
    case CMD_DATA:
    case CMD_END:
    case CMD_ABORT:
        return true;
    }
    return false;
}
#pragma GCC diagnostic pop
static_assert(knownUpstreamCommand(CMD_BEGIN), "see knownUpstreamCommand");

namespace {

using Bytes = std::vector<uint8_t>;

// What the module sends.
const Bytes KEEPALIVE_NOT_HEARING = {0x01, 0x03, 0xF0, 0xE1, 0x00};
const Bytes KEEPALIVE_HEARING = {0x04, 0x01, 0xD1, 0xF1, 0x00};
const Bytes BEGIN_FRAME = {0x06, 0x01, 0x01, 0x04, 0x76, 0x02, 0x01, 0x12, 0x11, 0x22, 0x33, 0x44, 0x55,
                           0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0xCE, 0x66, 0x00};
const Bytes DATA_FRAME = {0x03, 0x01, 0x02, 0x02, 0x04, 0x01, 0x03, 0xDE, 0xAD, 0x04, 0xEF, 0x88, 0x70, 0x00};
const Bytes END_FRAME = {0x05, 0x01, 0x03, 0x5D, 0x1E, 0x00};
const Bytes ABORT_FRAME = {0x05, 0x01, 0x04, 0xBA, 0x6E, 0x00};
const Bytes INFO_FRAME = {0x05, 0x01, 0x05, 0x9B, 0x7E, 0x00};
const Bytes ACTIVATE_FRAME = {0x04, 0x01, 0x06, 0x01, 0x12, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                              0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x30, 0x6F, 0x00};
// What the board answers.
const Bytes ANSWER_BEGIN_OK = {0x03, 0x01, 0x81, 0x01, 0x01, 0x01, 0x01, 0x03, 0x2F, 0xD8, 0x00};
const Bytes ANSWER_DATA_OK = {0x03, 0x01, 0x82, 0x01, 0x02, 0x04, 0x01, 0x03, 0x0F, 0xCA, 0x00};
const Bytes ANSWER_BAD_OFFSET = {0x04, 0x01, 0x82, 0x04, 0x02, 0x08, 0x01, 0x03, 0x68, 0x36, 0x00};
const Bytes ANSWER_VERIFY_FAILED = {0x05, 0x01, 0x83, 0x05, 0x01, 0x01, 0x01, 0x03, 0x8C, 0x06, 0x00};

const uint8_t MD5[MD5_LEN] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};

// Upstream's transport on a fake wire.
struct Module {
    Stream wire;
    UartTransport uart{wire};
    std::vector<Bytes> answers; // what arrived on the OTA channel

    Module() {
        fakeNow = 0;
        uart.begin();
        uart.onChannelData(UartTransport::CHANNEL_OTA,
                           [this](const uint8_t *data, size_t length) { answers.emplace_back(data, data + length); });
    }
    void receive(const Bytes &bytes) {
        wire.rx.insert(wire.rx.end(), bytes.begin(), bytes.end());
        uart.loop();
    }
    Bytes sent() {
        Bytes out = wire.tx;
        wire.tx.clear();
        return out;
    }
    Bytes sentFor(const uint8_t *request, size_t length) {
        sent();
        TEST_ASSERT_TRUE(uart.sendOn(UartTransport::CHANNEL_OTA, request, length));
        return sent();
    }
};

void assertBytes(const Bytes &expected, const Bytes &actual, const char *what) {
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected.size(), actual.size(), what);
    TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(expected.data(), actual.data(), expected.size(), what);
}

std::string readFile(const char *path) {
    FILE *file = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(file, path); // run from the project folder, as `pio test` does
    std::string text;
    char buffer[4096];
    for (size_t n; (n = fread(buffer, 1, sizeof(buffer), file)) > 0;)
        text.append(buffer, n);
    fclose(file);
    return text;
}

} // namespace

void setUp() {}
void tearDown() {}

void test_update_requests_are_unchanged_on_the_wire() {
    Module module;

    // Built as ControllerSlots (the module's sender) builds them, from upstream's constants and byte order.
    uint8_t begin[BEGIN_LEN];
    begin[0] = CMD_BEGIN;
    putU32(begin + 1, 161284);
    memcpy(begin + 5, MD5, MD5_LEN);
    assertBytes(BEGIN_FRAME, module.sentFor(begin, sizeof(begin)), "BEGIN");

    uint8_t data[DATA_HEADER_LEN + 4] = {CMD_DATA, 0, 0, 0, 0, 0xDE, 0xAD, 0x00, 0xEF};
    putU32(data + 1, 1024);
    assertBytes(DATA_FRAME, module.sentFor(data, sizeof(data)), "DATA");

    const uint8_t end = CMD_END, abort = CMD_ABORT, info = CMD_INFO;
    assertBytes(END_FRAME, module.sentFor(&end, 1), "END");
    assertBytes(ABORT_FRAME, module.sentFor(&abort, 1), "ABORT");
    assertBytes(INFO_FRAME, module.sentFor(&info, 1), "INFO");

    uint8_t activate[ACTIVATE_LEN];
    encodeActivate(1, MD5, activate);
    assertBytes(ACTIVATE_FRAME, module.sentFor(activate, sizeof(activate)), "ACTIVATE");
}

void test_answers_from_the_board_are_still_understood() {
    Module module;
    module.receive(ANSWER_BEGIN_OK);
    module.receive(ANSWER_DATA_OK);
    module.receive(ANSWER_BAD_OFFSET);
    module.receive(ANSWER_VERIFY_FAILED);

    TEST_ASSERT_EQUAL_UINT32(4, module.answers.size());
    const struct {
        uint8_t command, status;
        uint32_t value;
    } expected[] = {{CMD_BEGIN, STATUS_OK, 0},
                    {CMD_DATA, STATUS_OK, 1024},
                    {CMD_DATA, STATUS_BAD_OFFSET, 2048},
                    {CMD_END, STATUS_VERIFY_FAILED, 1}};
    for (size_t i = 0; i < 4; ++i) {
        const Bytes &answer = module.answers[i];
        TEST_ASSERT_EQUAL_UINT32(RESPONSE_LEN, answer.size());
        TEST_ASSERT_EQUAL_HEX8(expected[i].command | RESPONSE_FLAG, answer[0]);
        TEST_ASSERT_EQUAL_UINT8(expected[i].status, answer[1]);
        TEST_ASSERT_EQUAL_UINT32(expected[i].value, getU32(answer.data() + 2));
    }
}

void test_keepalive_handshake_is_unchanged() {
    Module module;

    fakeNow = 50;
    module.uart.loop();
    assertBytes(KEEPALIVE_NOT_HEARING, module.sent(), "keepalive before the board is heard");

    module.receive(KEEPALIVE_NOT_HEARING); // the board does not hear the module yet: no link
    TEST_ASSERT_FALSE(module.uart.isConnected());
    module.sent();

    module.receive(KEEPALIVE_HEARING);
    TEST_ASSERT_TRUE(module.uart.isConnected()); // the module starts an update only on a link that is up

    fakeNow += 300;
    module.uart.loop();
    assertBytes(KEEPALIVE_HEARING, module.sent(), "keepalive on a link that is up");
}

// The bootloader sends a keepalive every 250 ms, and before its first one listens FIRST_LISTEN_MS for the module's.
void test_keepalive_timing_still_suits_the_bootloader() {
    Module module;
    module.receive(KEEPALIVE_HEARING);
    module.sent();

    unsigned long lastSent = fakeNow;
    unsigned long longestGap = 0;
    for (unsigned long t = 1; t <= 3000; ++t) {
        fakeNow = t;
        if (t % 500 == 0) // every other keepalive of the board lost
            module.receive(KEEPALIVE_HEARING);
        else
            module.uart.loop();
        TEST_ASSERT_TRUE_MESSAGE(module.uart.isConnected(), "one lost keepalive drops the link");
        if (!module.sent().empty()) {
            longestGap = t - lastSent > longestGap ? t - lastSent : longestGap;
            lastSent = t;
        }
    }
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(gm_boot_link::FIRST_LISTEN_MS, longestGap);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(gm_boot_link::FIRST_LISTEN_MS, 3000 - lastSent);
}

// The sizes the frames above are too short to show: a full chunk, and the board's longest answer.
void test_largest_messages_are_unchanged_and_still_cross() {
    Module module;

    // Zero-free runs longer than 254 bytes, where COBS inserts a code byte of its own.
    Bytes chunk(DATA_HEADER_LEN + CHUNK_SIZE);
    chunk[0] = CMD_DATA;
    for (size_t i = DATA_HEADER_LEN; i < chunk.size(); ++i)
        chunk[i] = static_cast<uint8_t>(i % 300 == 0 ? 0 : i % 255 + 1);
    const Bytes wire = module.sentFor(chunk.data(), chunk.size());

    // Recorded as length and FNV-1a of the whole frame, from the separate implementation.
    uint32_t hash = 2166136261u;
    for (uint8_t byte : wire)
        hash = (hash ^ byte) * 16777619u;
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1037, wire.size(), "full DATA frame");
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(0x455FB6EB, hash, "full DATA frame");

    static gm_boot_link::Link bootloader;
    bootloader.begin(0);
    unsigned frames = 0;
    for (uint8_t byte : wire) {
        if (bootloader.receive(byte, 1)) {
            ++frames;
            TEST_ASSERT_EQUAL_UINT32(chunk.size(), bootloader.payloadLength());
            TEST_ASSERT_EQUAL_HEX8_ARRAY(chunk.data(), bootloader.payload(), chunk.size());
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1, frames);

    Bytes info(INFO_RESPONSE_LEN, 0x5A);
    info[0] = CMD_INFO | RESPONSE_FLAG;
    uint8_t stage[256];
    uint8_t out[256];
    const size_t length =
        gm_boot_link::encodeFrame(gm_boot_link::CHANNEL_OTA, info.data(), info.size(), stage, sizeof(stage), out, sizeof(out));
    TEST_ASSERT_NOT_EQUAL(0, length);
    module.receive(Bytes(out, out + length));
    TEST_ASSERT_EQUAL_UINT32(1, module.answers.size());
    assertBytes(info, module.answers[0], "INFO answer");
}

// firmware-update.md 10 also freezes the controller's version in its system info: field 2, up to 24 bytes.
void test_system_info_version_field_is_unchanged() {
    const std::string proto = readFile("lib/NanoPbComm/proto/gaggimate.proto");
    const size_t start = proto.find("message SystemInfo {");
    TEST_ASSERT_TRUE(start != std::string::npos);
    const std::string message = proto.substr(start, proto.find('}', start) - start);
    TEST_ASSERT_TRUE_MESSAGE(message.find("string version = 2;") != std::string::npos, "SystemInfo.version moved");

    const std::string options = readFile("lib/NanoPbComm/proto/gaggimate.options");
    TEST_ASSERT_TRUE_MESSAGE(options.find("gaggimate.SystemInfo.version max_size:24") != std::string::npos,
                             "SystemInfo.version size changed");
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_update_requests_are_unchanged_on_the_wire);
    RUN_TEST(test_answers_from_the_board_are_still_understood);
    RUN_TEST(test_keepalive_handshake_is_unchanged);
    RUN_TEST(test_keepalive_timing_still_suits_the_bootloader);
    RUN_TEST(test_largest_messages_are_unchanged_and_still_cross);
    RUN_TEST(test_system_info_version_field_is_unchanged);
    return UNITY_END();
}
