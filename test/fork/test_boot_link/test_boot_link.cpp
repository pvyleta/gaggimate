// Pins the bootloader's end of the J1 link (fork/stm32/lib/boot/src/gm_boot_link_logic.h). The frames fed in are built
// the way UartTransport::writeFrame() and sendKeepalive() build them, with UartFraming.h, so the bootloader and the module's
// transport cannot drift apart unnoticed. Host-side: pio test -e native -f fork/test_boot_link.
#include <unity.h>

#include <string.h>
#include <vector>

#include <gm_boot_link_logic.cpp> // the code under test, built into this test program
#include <gm_boot_link_logic.h>

using namespace gm_boot_link;

void setUp() {}
void tearDown() {}

namespace {

// UartTransport::writeFrame(): COBS(header || data || crc16) || 0x00.
std::vector<uint8_t> transportFrame(const uint8_t *header, size_t headerLength, const uint8_t *data, size_t length) {
    std::vector<uint8_t> body(header, header + headerLength);
    body.insert(body.end(), data, data + length);
    const uint16_t crc = gm_uart::crc16(body.data(), body.size());
    body.push_back(static_cast<uint8_t>(crc & 0xFF));
    body.push_back(static_cast<uint8_t>(crc >> 8));
    std::vector<uint8_t> out(gm_uart::cobsMaxEncodedLen(body.size()) + 1);
    const size_t encoded = gm_uart::cobsEncode(body.data(), body.size(), out.data());
    out.resize(encoded);
    out.push_back(0x00);
    return out;
}

std::vector<uint8_t> moduleKeepalive(bool hearsUs) {
    const uint8_t flags = hearsUs ? KEEPALIVE_HEARS_PEER : 0;
    return transportFrame(&flags, 1, nullptr, 0);
}

std::vector<uint8_t> channelFrame(uint8_t channel, const uint8_t *data, size_t length) {
    return transportFrame(&channel, 1, data, length);
}

// Feeds every byte; returns how many OTA frames came out.
int feed(Link &link, const std::vector<uint8_t> &bytes, uint32_t now) {
    int frames = 0;
    for (uint8_t byte : bytes)
        frames += link.receive(byte, now) ? 1 : 0;
    return frames;
}

} // namespace

void test_listens_first_then_searches_every_50_ms() {
    Link link;
    link.begin(1000);
    uint8_t flags = 0xEE;
    for (uint32_t t = 1000; t < 1000 + FIRST_LISTEN_MS; t += 10)
        TEST_ASSERT_FALSE(link.keepaliveDue(t, flags));
    TEST_ASSERT_TRUE(link.keepaliveDue(1300, flags));
    TEST_ASSERT_EQUAL_HEX8(0, flags); // hears nothing yet
    TEST_ASSERT_FALSE(link.keepaliveDue(1349, flags));
    TEST_ASSERT_TRUE(link.keepaliveDue(1350, flags));
    TEST_ASSERT_FALSE(link.connected());
}

void test_a_module_heard_during_the_listen_is_answered_at_once_as_heard() {
    // The application just reset into the bootloader; the module's keepalives (every 250 ms, it heard the application) go on.
    Link link;
    link.begin(0);
    uint8_t flags = 0;
    TEST_ASSERT_FALSE(link.keepaliveDue(100, flags));
    TEST_ASSERT_EQUAL(0, feed(link, moduleKeepalive(true), 120));
    TEST_ASSERT_TRUE(link.connected());
    TEST_ASSERT_TRUE(link.keepaliveDue(120, flags));
    TEST_ASSERT_EQUAL_HEX8(KEEPALIVE_HEARS_PEER, flags); // the first keepalive the module sees already says we hear it
    TEST_ASSERT_FALSE(link.keepaliveDue(369, flags));    // connected: every 250 ms
    TEST_ASSERT_TRUE(link.keepaliveDue(370, flags));
    TEST_ASSERT_EQUAL_HEX8(KEEPALIVE_HEARS_PEER, flags);
}

void test_a_peer_that_does_not_hear_us_is_not_connected() {
    Link link;
    link.begin(0);
    feed(link, moduleKeepalive(false), 10);
    TEST_ASSERT_TRUE(link.hearing());
    TEST_ASSERT_FALSE(link.connected());
    uint8_t flags = 0;
    TEST_ASSERT_TRUE(link.keepaliveDue(10, flags));
    TEST_ASSERT_EQUAL_HEX8(KEEPALIVE_HEARS_PEER, flags);
    TEST_ASSERT_TRUE(link.keepaliveDue(60, flags)); // still searching: every 50 ms
}

void test_an_empty_keepalive_counts_as_heard_by_the_peer() {
    Link link;
    link.begin(0);
    feed(link, transportFrame(nullptr, 0, nullptr, 0), 10); // a peer without the handshake
    TEST_ASSERT_TRUE(link.connected());
}

void test_link_times_out_after_a_second_of_silence() {
    Link link;
    link.begin(0);
    feed(link, moduleKeepalive(true), 0);
    uint8_t flags = 0;
    TEST_ASSERT_TRUE(link.keepaliveDue(0, flags));
    TEST_ASSERT_TRUE(link.keepaliveDue(1000, flags));
    TEST_ASSERT_TRUE(link.connected());
    TEST_ASSERT_TRUE(link.keepaliveDue(1250, flags));
    TEST_ASSERT_FALSE(link.connected());
    TEST_ASSERT_FALSE(link.hearing());
    TEST_ASSERT_EQUAL_HEX8(0, flags);
    TEST_ASSERT_TRUE(link.keepaliveDue(1300, flags)); // back to searching
}

void test_an_ota_frame_comes_out_whole() {
    Link link;
    link.begin(0);
    uint8_t request[1029];
    for (size_t i = 0; i < sizeof(request); ++i)
        request[i] = static_cast<uint8_t>(i * 13 + 1); // zeros included, so COBS has work
    request[0] = 0x02;
    TEST_ASSERT_EQUAL(1, feed(link, channelFrame(CHANNEL_OTA, request, sizeof(request)), 5));
    TEST_ASSERT_EQUAL_UINT32(sizeof(request), link.payloadLength());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(request, link.payload(), sizeof(request));
    TEST_ASSERT_TRUE(link.connected()); // data implies the peer hears us
}

void test_frames_on_other_channels_are_dropped_but_heard() {
    Link link;
    link.begin(0);
    const uint8_t ping[] = {1, 2, 3};
    TEST_ASSERT_EQUAL(0, feed(link, channelFrame(0, ping, sizeof(ping)), 5)); // protocol channel
    TEST_ASSERT_EQUAL(0, feed(link, channelFrame(2, ping, sizeof(ping)), 6)); // log channel
    TEST_ASSERT_TRUE(link.hearing());
    TEST_ASSERT_EQUAL_UINT32(0, link.dropped());
}

void test_bad_frames_are_counted_and_the_next_one_is_read() {
    Link link;
    link.begin(0);
    const uint8_t info[] = {0x05};
    std::vector<uint8_t> bad = channelFrame(CHANNEL_OTA, info, 1);
    bad[1] ^= 0x40; // CRC fails
    TEST_ASSERT_EQUAL(0, feed(link, bad, 1));
    TEST_ASSERT_EQUAL_UINT32(1, link.dropped());
    TEST_ASSERT_FALSE(link.hearing());
    std::vector<uint8_t> noise(ENCODED_CAP + 10, 0x55); // longer than any frame, then a delimiter
    noise.push_back(0x00);
    TEST_ASSERT_EQUAL(0, feed(link, noise, 2));
    TEST_ASSERT_EQUAL_UINT32(1, link.dropped()); // an overlong frame is dropped silently, as UartTransport does
    TEST_ASSERT_EQUAL(1, feed(link, channelFrame(CHANNEL_OTA, info, 1), 3));
    TEST_ASSERT_EQUAL_UINT32(1, link.payloadLength());
    TEST_ASSERT_EQUAL_HEX8(0x05, link.payload()[0]);
}

void test_encoders_match_the_transport() {
    uint8_t out[16];
    const size_t length = encodeKeepalive(KEEPALIVE_HEARS_PEER, out, sizeof(out));
    const std::vector<uint8_t> expected = moduleKeepalive(true);
    TEST_ASSERT_EQUAL_UINT32(expected.size(), length);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected.data(), out, length);
    TEST_ASSERT_EQUAL_UINT32(0, encodeKeepalive(0, out, 3));

    uint8_t answer[198];
    for (size_t i = 0; i < sizeof(answer); ++i)
        answer[i] = static_cast<uint8_t>(i % 7);
    uint8_t stage[1 + sizeof(answer) + 2];
    uint8_t frame[gm_uart::cobsMaxEncodedLen(sizeof(stage)) + 1];
    const size_t frameLength = encodeFrame(CHANNEL_OTA, answer, sizeof(answer), stage, sizeof(stage), frame, sizeof(frame));
    const std::vector<uint8_t> reference = channelFrame(CHANNEL_OTA, answer, sizeof(answer));
    TEST_ASSERT_EQUAL_UINT32(reference.size(), frameLength);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(reference.data(), frame, frameLength);
    TEST_ASSERT_EQUAL_UINT32(0, encodeFrame(CHANNEL_OTA, answer, sizeof(answer), stage, sizeof(stage) - 1, frame, sizeof(frame)));

    // And the bootloader reads its own frames back.
    Link link;
    link.begin(0);
    int frames = 0;
    for (size_t i = 0; i < frameLength; ++i)
        frames += link.receive(frame[i], 1) ? 1 : 0;
    TEST_ASSERT_EQUAL(1, frames);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(answer, link.payload(), sizeof(answer));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_listens_first_then_searches_every_50_ms);
    RUN_TEST(test_a_module_heard_during_the_listen_is_answered_at_once_as_heard);
    RUN_TEST(test_a_peer_that_does_not_hear_us_is_not_connected);
    RUN_TEST(test_an_empty_keepalive_counts_as_heard_by_the_peer);
    RUN_TEST(test_link_times_out_after_a_second_of_silence);
    RUN_TEST(test_an_ota_frame_comes_out_whole);
    RUN_TEST(test_frames_on_other_channels_are_dropped_but_heard);
    RUN_TEST(test_bad_frames_are_counted_and_the_next_one_is_read);
    RUN_TEST(test_encoders_match_the_transport);
    return UNITY_END();
}
