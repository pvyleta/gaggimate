// Unit tests: the pure parts of the STM32 build's I2C bus recovery (fork/stm32/lib/runtime/src/gm_i2c_recovery_logic.h):
// when ADSAdc's bus is recovered, and the line sequence that frees it, against a model of a device stuck in a read.
// Host-side, no device headers: pio test -e native -f fork/test_i2c_recovery.

#include <unity.h>

#include <stdint.h>

#include <gm_i2c_recovery_logic.cpp> // the code under test, built into this test program
#include <gm_i2c_recovery_logic.h>

namespace rc = i2c_recovery;

void setUp() {}
void tearDown() {}

// ---- A bus with one device on it --------------------------------------------------------------------------------------------
// Open drain: a line is high only while neither side pulls it low. The device is a slave transmitter partway through a read,
// as a glitch can leave the ADS1015: it puts each bit on SDA after SCL falls, lets SDA go for the acknowledge, samples it as
// SCL rises, sends the next byte after an ACK and stops after a NACK. A STOP (SDA rising while SCL is high) makes it idle.
class Bus {
  public:
    enum class Device { IDLE, SENDING, DONE, DEAD };

    // The device in the middle of sending `byte`: bit 7..0 on SDA now, or -1 for an acknowledge slot that the master has
    // acknowledged, so that the next SCL fall starts the next byte (the same again).
    void sending(uint8_t byte, int bit) {
        _device = Device::SENDING;
        _byte = byte;
        _bit = bit;
        _devSda = bit < 0 || ((byte >> bit) & 1);
        place();
    }
    void dead() {
        _device = Device::DEAD;
        _devSda = false;
        place();
    }
    void holdScl() {
        _devScl = false;
        place();
    }

    // What clockFree() sees.
    bool sda() const { return _sda; }
    bool scl() const { return _scl; }
    void setSda(bool high) {
        _masterSda = high;
        settle();
    }
    void setScl(bool high) {
        _masterScl = high;
        settle();
    }
    void halfClock() { ++halfClocks; }

    Device device() const { return _device; }
    bool masterLetGo() const { return _masterSda && _masterScl; }
    int starts = 0;
    int stops = 0;
    int falls = 0;
    int halfClocks = 0;

  private:
    // The state a test starts from: the lines as the two sides drive them, no edges and nothing counted.
    void place() {
        _sda = _masterSda && _devSda;
        _scl = _masterScl && _devScl;
    }
    void settle() {
        const bool sda = _masterSda && _devSda;
        const bool scl = _masterScl && _devScl;
        if (_scl && scl && _sda != sda) {
            if (sda)
                onStop();
            else
                ++starts;
        }
        const bool fell = _scl && !scl;
        const bool rose = !_scl && scl;
        _sda = sda;
        _scl = scl;
        if (fell)
            onFall();
        if (rose)
            onRise();
        _sda = _masterSda && _devSda; // the device changes SDA only while SCL is low: no START or STOP
    }
    void onStop() {
        ++stops;
        if (_device != Device::DEAD) {
            _device = Device::IDLE;
            _devSda = true;
        }
    }
    void onFall() {
        ++falls;
        if (_device != Device::SENDING)
            return;
        if (_bit < 0) { // acknowledged: the next byte, the same again
            _bit = 7;
        } else {
            --_bit; // 0 becomes -1, the acknowledge slot
        }
        _devSda = _bit < 0 || ((_byte >> _bit) & 1);
    }
    void onRise() {
        if (_device == Device::SENDING && _bit < 0 && _sda) {
            _device = Device::DONE; // NACK: the device lets go and waits for a STOP or START
            _devSda = true;
        }
    }

    Device _device = Device::IDLE;
    uint8_t _byte = 0;
    int _bit = 0;
    bool _masterSda = true;
    bool _masterScl = true;
    bool _devSda = true;
    bool _devScl = true;
    bool _sda = true;
    bool _scl = true;
};

// ---- clockFree() ------------------------------------------------------------------------------------------------------------
void test_an_idle_bus_gets_one_clock_and_a_stop() {
    Bus bus;
    const rc::Result result = rc::clockFree(bus);
    TEST_ASSERT_EQUAL_UINT8(1, result.clocks);
    TEST_ASSERT_TRUE(result.sdaHigh);
    TEST_ASSERT_TRUE(result.sclHigh);
    TEST_ASSERT_EQUAL_INT(0, bus.starts);
    TEST_ASSERT_EQUAL_INT(1, bus.stops);
    TEST_ASSERT_TRUE(bus.masterLetGo());
}

void test_a_device_stuck_anywhere_in_a_zero_byte_is_freed_within_nine_clocks() {
    for (int bit = 7; bit >= 0; --bit) {
        Bus bus;
        bus.sending(0x00, bit);
        TEST_ASSERT_FALSE(bus.sda()); // stuck: the device holds SDA low
        const rc::Result result = rc::clockFree(bus);
        TEST_ASSERT_TRUE_MESSAGE(result.sdaHigh, "SDA still low");
        TEST_ASSERT_TRUE(result.sclHigh);
        TEST_ASSERT_LESS_OR_EQUAL_UINT8(rc::MAX_CLOCKS, result.clocks);
        TEST_ASSERT_EQUAL_INT(bus.falls, result.clocks); // one SCL fall per clock, no more
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, bus.starts, "the recovery must never start a transfer");
        TEST_ASSERT_GREATER_OR_EQUAL_INT(1, bus.stops);
        TEST_ASSERT_TRUE(bus.device() == Bus::Device::IDLE);
        TEST_ASSERT_TRUE(bus.masterLetGo());
    }
}

void test_the_worst_case_takes_all_nine_clocks() {
    // Between two bytes after an ACK, about to send a zero byte: the first clock brings out bit 7, seven more bring out the
    // rest, and the ninth is the acknowledge slot, where the master's release becomes a STOP.
    Bus bus;
    bus.sending(0x00, -1);
    const rc::Result result = rc::clockFree(bus);
    TEST_ASSERT_TRUE(result.sdaHigh);
    TEST_ASSERT_EQUAL_UINT8(rc::MAX_CLOCKS, result.clocks);
    TEST_ASSERT_EQUAL_INT(0, bus.starts);
    TEST_ASSERT_TRUE(bus.device() == Bus::Device::IDLE);
}

void test_a_device_at_bit_seven_needs_eight_clocks() {
    Bus bus;
    bus.sending(0x00, 7);
    const rc::Result result = rc::clockFree(bus);
    TEST_ASSERT_TRUE(result.sdaHigh);
    TEST_ASSERT_EQUAL_UINT8(8, result.clocks);
}

void test_any_byte_at_any_bit_is_freed_without_a_start() {
    const uint8_t bytes[] = {0x00, 0xFF, 0xA5, 0x5A, 0x80, 0x01, 0x7F, 0xFE};
    for (uint8_t byte : bytes) {
        for (int bit = 7; bit >= -1; --bit) {
            Bus bus;
            bus.sending(byte, bit);
            const rc::Result result = rc::clockFree(bus);
            TEST_ASSERT_TRUE(result.sdaHigh);
            TEST_ASSERT_LESS_OR_EQUAL_UINT8(rc::MAX_CLOCKS, result.clocks);
            TEST_ASSERT_EQUAL_INT(0, bus.starts);
            TEST_ASSERT_TRUE(bus.device() == Bus::Device::IDLE);
        }
    }
}

void test_a_device_sending_ones_looks_free_and_is_stopped_at_once() {
    Bus bus;
    bus.sending(0xFF, 7); // sends ones: SDA high, the bus looks free
    const rc::Result result = rc::clockFree(bus);
    TEST_ASSERT_EQUAL_UINT8(1, result.clocks);
    TEST_ASSERT_TRUE(result.sdaHigh);
    TEST_ASSERT_TRUE(bus.device() == Bus::Device::IDLE); // the STOP ended its read
}

void test_a_dead_device_gets_nine_clocks_and_is_reported() {
    Bus bus;
    bus.dead();
    const rc::Result result = rc::clockFree(bus);
    TEST_ASSERT_EQUAL_UINT8(rc::MAX_CLOCKS, result.clocks);
    TEST_ASSERT_FALSE(result.sdaHigh);
    TEST_ASSERT_TRUE(result.sclHigh);
    TEST_ASSERT_EQUAL_INT(0, bus.starts);
    TEST_ASSERT_EQUAL_INT(0, bus.stops);
    TEST_ASSERT_TRUE(bus.masterLetGo());
}

void test_scl_held_low_stops_at_once_after_a_bounded_wait() {
    Bus bus;
    bus.holdScl();
    const rc::Result result = rc::clockFree(bus);
    TEST_ASSERT_EQUAL_UINT8(0, result.clocks);
    TEST_ASSERT_FALSE(result.sclHigh);
    TEST_ASSERT_EQUAL_INT(0, bus.falls);
    TEST_ASSERT_LESS_OR_EQUAL_INT(rc::SCL_RISE_HALF_CLOCKS + 1, bus.halfClocks);
    TEST_ASSERT_TRUE(bus.masterLetGo());
}

// ---- Monitor ----------------------------------------------------------------------------------------------------------------
constexpr int64_t MS = 1000;

void test_two_failures_then_a_sample_recover_nothing() {
    rc::Monitor m;
    TEST_ASSERT_FALSE(m.step(true, false, 0));
    TEST_ASSERT_FALSE(m.step(true, false, 2 * MS));
    TEST_ASSERT_FALSE(m.step(false, true, 4 * MS));
    TEST_ASSERT_FALSE(m.step(true, false, 6 * MS));
    TEST_ASSERT_FALSE(m.step(true, false, 8 * MS));
    TEST_ASSERT_EQUAL_UINT32(0, m.totalRecoveries());
}

void test_three_failures_in_a_row_recover_at_once() {
    rc::Monitor m;
    TEST_ASSERT_FALSE(m.step(true, false, 0));
    TEST_ASSERT_FALSE(m.step(true, false, 2 * MS));
    TEST_ASSERT_TRUE(m.step(true, false, 4 * MS));
    m.recovered(5 * MS);
    TEST_ASSERT_EQUAL_UINT32(1, m.episodeRecoveries());
    TEST_ASSERT_EQUAL_UINT32(1, m.totalRecoveries());
}

void test_steps_that_neither_fail_nor_deliver_change_nothing() {
    rc::Monitor m;
    m.step(true, false, 0);
    m.step(true, false, 1 * MS);
    for (int i = 0; i < 10; ++i)
        TEST_ASSERT_FALSE(m.step(false, false, (2 + i) * MS)); // waiting for a conversion
    TEST_ASSERT_TRUE(m.step(true, false, 20 * MS));
}

void test_a_step_that_delivers_and_then_fails_counts_one_failure() {
    rc::Monitor m;
    m.step(true, false, 0);
    m.step(true, false, 1 * MS);
    TEST_ASSERT_FALSE(m.step(true, true, 2 * MS)); // the sample resets the count, the failed request starts it again
    TEST_ASSERT_FALSE(m.step(true, false, 3 * MS));
    TEST_ASSERT_TRUE(m.step(true, false, 4 * MS));
}

// Three failed steps at the same time; true if the third asks for a recovery.
bool failThree(rc::Monitor &m, int64_t now) {
    m.step(true, false, now);
    m.step(true, false, now);
    return m.step(true, false, now);
}

void test_the_wait_doubles_with_each_recovery_of_an_episode() {
    rc::Monitor m;
    const uint32_t expected[] = {500, 1000, 2000, 4000, 8000, 16000, 16000, 16000};
    int64_t now = 0;
    for (uint32_t wait : expected) {
        TEST_ASSERT_TRUE(failThree(m, now));
        m.recovered(now);
        TEST_ASSERT_EQUAL_UINT32(wait, m.waitMs());
        // The failures go on: no recovery until the wait has passed.
        TEST_ASSERT_FALSE(failThree(m, now + static_cast<int64_t>(wait) * MS - 1));
        now += static_cast<int64_t>(wait) * MS;
    }
}

void test_a_sample_ends_the_episode_but_keeps_the_half_second() {
    rc::Monitor m;
    for (int i = 0; i < 3; ++i)
        m.step(true, false, 0);
    m.recovered(0);
    for (int i = 0; i < 3; ++i)
        m.step(true, false, 600 * MS);
    m.recovered(600 * MS);
    TEST_ASSERT_EQUAL_UINT32(1000, m.waitMs());
    m.step(false, true, 610 * MS); // the bus works again
    TEST_ASSERT_EQUAL_UINT32(0, m.episodeRecoveries());
    TEST_ASSERT_EQUAL_UINT32(500, m.waitMs());
    // It fails again at once: three failures, but the last recovery was under 0.5 s ago.
    TEST_ASSERT_FALSE(m.step(true, false, 620 * MS));
    TEST_ASSERT_FALSE(m.step(true, false, 630 * MS));
    TEST_ASSERT_FALSE(m.step(true, false, 640 * MS));
    TEST_ASSERT_FALSE(m.step(true, false, 1099 * MS));
    TEST_ASSERT_TRUE(m.step(true, false, 1100 * MS));
    m.recovered(1100 * MS);
    TEST_ASSERT_EQUAL_UINT32(1, m.episodeRecoveries());
    TEST_ASSERT_EQUAL_UINT32(3, m.totalRecoveries());
}

void test_a_long_outage_does_not_overflow_the_counters() {
    rc::Monitor m;
    int64_t now = 0;
    for (int i = 0; i < 1000; ++i) {
        while (!m.step(true, false, now))
            now += 100 * MS;
        m.recovered(now);
    }
    TEST_ASSERT_EQUAL_UINT32(1000, m.episodeRecoveries());
    TEST_ASSERT_EQUAL_UINT32(rc::LONGEST_RETRY_MS, m.waitMs());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_an_idle_bus_gets_one_clock_and_a_stop);
    RUN_TEST(test_a_device_stuck_anywhere_in_a_zero_byte_is_freed_within_nine_clocks);
    RUN_TEST(test_the_worst_case_takes_all_nine_clocks);
    RUN_TEST(test_a_device_at_bit_seven_needs_eight_clocks);
    RUN_TEST(test_any_byte_at_any_bit_is_freed_without_a_start);
    RUN_TEST(test_a_device_sending_ones_looks_free_and_is_stopped_at_once);
    RUN_TEST(test_a_dead_device_gets_nine_clocks_and_is_reported);
    RUN_TEST(test_scl_held_low_stops_at_once_after_a_bounded_wait);
    RUN_TEST(test_two_failures_then_a_sample_recover_nothing);
    RUN_TEST(test_three_failures_in_a_row_recover_at_once);
    RUN_TEST(test_steps_that_neither_fail_nor_deliver_change_nothing);
    RUN_TEST(test_a_step_that_delivers_and_then_fails_counts_one_failure);
    RUN_TEST(test_the_wait_doubles_with_each_recovery_of_an_episode);
    RUN_TEST(test_a_sample_ends_the_episode_but_keeps_the_half_second);
    RUN_TEST(test_a_long_outage_does_not_overflow_the_counters);
    return UNITY_END();
}
