// Pins which channel the display's own access point takes (src/display/util/ApChannel.h).
#include <unity.h>

#include "../../../src/display/util/ApChannel.h"

void setUp() {}
void tearDown() {}

namespace {

void test_nothing_heard_takes_the_first_candidate() { TEST_ASSERT_EQUAL_UINT8(6, ApChannel().best()); }

void test_an_empty_channel_1_is_never_taken() {
    ApChannel channel;
    channel.add(6, -40);
    channel.add(11, -40);
    TEST_ASSERT_NOT_EQUAL(1, channel.best());
}

void test_one_strong_network_outweighs_several_weak_ones() {
    ApChannel channel;
    channel.add(6, -45);
    for (int i = 0; i < 8; i++)
        channel.add(11, -80);
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

void test_a_neighbouring_channel_counts() {
    ApChannel channel;
    channel.add(8, -50); // two away from 6, three from 11
    TEST_ASSERT_EQUAL_UINT8(11, channel.best());
}

void test_channels_without_overlap_do_not_count() {
    ApChannel channel;
    channel.add(1, -30);
    channel.add(11, -85);
    TEST_ASSERT_EQUAL_UINT8(6, channel.best());
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_heard_takes_the_first_candidate);
    RUN_TEST(test_an_empty_channel_1_is_never_taken);
    RUN_TEST(test_one_strong_network_outweighs_several_weak_ones);
    RUN_TEST(test_a_neighbouring_channel_counts);
    RUN_TEST(test_channels_without_overlap_do_not_count);
    return UNITY_END();
}
