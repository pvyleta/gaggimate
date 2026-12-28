// Pins the name of a device's own Wi-Fi network (fork/display/ApName.h).
#include <unity.h>

#include <ApName.h>

void setUp() {}
void tearDown() {}

namespace {

// MAC 34:85:18:0A:0B:2C as ESP.getEfuseMac() returns it.
constexpr uint64_t MAC = 0x2C0B0A188534ULL;

void test_ends_in_the_last_four_digits_of_the_mac() {
    char name[ap_name::MAX_BYTES];
    ap_name::format(name, "GaggiMate", MAC);
    TEST_ASSERT_EQUAL_STRING("GaggiMate-0B2C", name);
}

void test_a_long_base_keeps_the_digits() {
    char name[ap_name::MAX_BYTES];
    ap_name::format(name, "0123456789012345678901234567890123456789", MAC);
    TEST_ASSERT_EQUAL_STRING("012345678901234567890123456-0B2C", name);
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ends_in_the_last_four_digits_of_the_mac);
    RUN_TEST(test_a_long_base_keeps_the_digits);
    return UNITY_END();
}
