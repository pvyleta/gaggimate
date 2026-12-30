// Pins which channel the display's own access point takes (src/display/util/ApChannel.h).
#include <unity.h>

#include "../../../src/display/util/ApChannel.h"
#include "../../../src/display/util/HomeWifiRetry.h"

void setUp() {}
void tearDown() {}

namespace {

void test_nothing_heard_takes_the_first_candidate() { TEST_ASSERT_EQUAL_UINT8(6, ApChannel().best()); }

// Indexes into CANDIDATES
constexpr size_t SIX = 0;
constexpr size_t ELEVEN = 1;
constexpr size_t ONE = 2;

void test_the_measured_noise_of_the_bad_place_rules_out_channel_1() {
    ApChannel channel;
    channel.add(6, -40); // 1 looks the emptiest
    channel.add(11, -50);
    channel.addNoise(SIX, -96);
    channel.addNoise(ELEVEN, -96);
    channel.addNoise(ONE, -73);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
    TEST_ASSERT_FALSE(channel.allLoud());
}

void test_an_out_of_range_reading_is_loud() {
    ApChannel channel;
    channel.add(6, -40);
    channel.add(11, -40);
    channel.addNoise(ONE, -128);
    TEST_ASSERT_NOT_EQUAL(1, channel.best());
}

void test_a_pause_of_the_source_does_not_hide_it() {
    ApChannel channel;
    channel.add(11, -80);
    for (const int noise : {-96, -73, -96})
        channel.addNoise(SIX, noise);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

// Seen on the owner's machine: the source paused during all measurements, and channel 1 looked quiet and empty.
void test_a_channel_where_nobody_is_heard_comes_second() {
    ApChannel channel;
    channel.add(8, -50);
    channel.add(11, -60);
    for (const size_t candidate : {SIX, ELEVEN, ONE})
        channel.addNoise(candidate, -97);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

void test_the_rules_are_the_same_for_every_channel() {
    for (const size_t quietest : {SIX, ELEVEN, ONE}) {
        ApChannel channel;
        for (const size_t candidate : {SIX, ELEVEN, ONE}) {
            channel.add(ApChannel::CANDIDATES[candidate], candidate == quietest ? -85 : -40);
            channel.addNoise(candidate, -95);
        }
        TEST_ASSERT_EQUAL_UINT8(ApChannel::CANDIDATES[quietest], channel.best());
    }
}

void test_a_channel_that_was_loud_is_avoided_in_the_next_search() {
    ApChannel channel;
    channel.addNoise(ELEVEN, -73);
    channel.startSearch();
    channel.add(6, -40);
    channel.add(11, -80);
    for (const size_t candidate : {SIX, ELEVEN, ONE})
        channel.addNoise(candidate, -97);
    TEST_ASSERT_EQUAL_UINT8(6, channel.best());
    TEST_ASSERT_FALSE(channel.allLoud());
}

void test_the_open_channel_that_turned_loud_is_left() {
    ApChannel channel;
    channel.markLoud(6);
    channel.startSearch();
    for (const size_t candidate : {SIX, ELEVEN, ONE})
        channel.addNoise(candidate, -97);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

void test_a_channel_that_was_loud_beats_one_that_is_loud_now() {
    ApChannel channel;
    channel.addNoise(ONE, -73);
    channel.startSearch();
    channel.addNoise(SIX, -70);
    channel.addNoise(ELEVEN, -70);
    channel.addNoise(ONE, -97);
    TEST_ASSERT_EQUAL_UINT8(1, channel.best());
}

void test_with_noise_everywhere_the_least_loud_wins() {
    ApChannel channel;
    channel.addNoise(SIX, -128);
    channel.addNoise(ELEVEN, -80);
    channel.addNoise(ONE, -70);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
    TEST_ASSERT_TRUE(channel.allLoud());
}

void test_the_watch_gives_up_after_two_loud_measurements_in_a_row() {
    ApChannelWatch watch;
    TEST_ASSERT_FALSE(watch.measured(-73));
    TEST_ASSERT_FALSE(watch.measured(-96));
    TEST_ASSERT_FALSE(watch.measured(-73));
    TEST_ASSERT_TRUE(watch.measured(-128));
}

void test_the_watch_waits_while_a_client_is_connected() {
    ApChannelWatch watch;
    watch.start(0);
    TEST_ASSERT_FALSE(watch.isDue(ApChannelWatch::INTERVAL_MS - 1, false, false));
    TEST_ASSERT_TRUE(watch.isDue(ApChannelWatch::INTERVAL_MS, false, false));
    TEST_ASSERT_FALSE(watch.isDue(ApChannelWatch::INTERVAL_MS * 3, true, false));
    TEST_ASSERT_FALSE(watch.isDue(ApChannelWatch::INTERVAL_MS * 3 + 1, false, false));
}

void test_one_strong_network_outweighs_several_weak_ones() {
    ApChannel channel;
    channel.add(1, -30);
    channel.add(6, -45);
    for (int i = 0; i < 8; i++)
        channel.add(11, -80);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

void test_a_neighbouring_channel_counts() {
    ApChannel channel;
    channel.add(1, -30);
    channel.add(8, -50); // two away from 6, three from 11
    channel.add(11, -85);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

void test_channels_without_overlap_do_not_count() {
    ApChannel channel;
    channel.add(1, -30);
    channel.add(11, -60);
    channel.add(6, -85);
    TEST_ASSERT_EQUAL_UINT8(6, channel.best());
}

void test_the_watch_measures_between_the_tries_for_the_home_wifi() {
    ApChannelWatch watch;
    HomeWifiRetry retry;
    watch.start(0);
    retry.start(0);
    int measurements = 0;
    bool gaveUp = false;
    uint32_t tryStarted = 0;
    for (uint32_t now = 0; now < 5 * HomeWifiRetry::INTERVAL_MS + 30000; now += 5) {
        if (retry.update(now, false, false, false) == HomeWifiRetry::Action::Begin)
            tryStarted = now;
        if (retry.isTrying() && now - tryStarted >= 3400) // the station reports that the network is not there
            retry.failed(now);
        if (watch.isDue(now, false, retry.isTrying())) {
            measurements++;
            gaveUp = watch.measured(-73) || gaveUp;
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL(4, measurements);
    TEST_ASSERT_TRUE(gaveUp);
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_heard_takes_the_first_candidate);
    RUN_TEST(test_the_measured_noise_of_the_bad_place_rules_out_channel_1);
    RUN_TEST(test_an_out_of_range_reading_is_loud);
    RUN_TEST(test_a_pause_of_the_source_does_not_hide_it);
    RUN_TEST(test_a_channel_where_nobody_is_heard_comes_second);
    RUN_TEST(test_the_rules_are_the_same_for_every_channel);
    RUN_TEST(test_a_channel_that_was_loud_is_avoided_in_the_next_search);
    RUN_TEST(test_the_open_channel_that_turned_loud_is_left);
    RUN_TEST(test_a_channel_that_was_loud_beats_one_that_is_loud_now);
    RUN_TEST(test_with_noise_everywhere_the_least_loud_wins);
    RUN_TEST(test_the_watch_gives_up_after_two_loud_measurements_in_a_row);
    RUN_TEST(test_the_watch_waits_while_a_client_is_connected);
    RUN_TEST(test_the_watch_measures_between_the_tries_for_the_home_wifi);
    RUN_TEST(test_one_strong_network_outweighs_several_weak_ones);
    RUN_TEST(test_a_neighbouring_channel_counts);
    RUN_TEST(test_channels_without_overlap_do_not_count);
    return UNITY_END();
}
