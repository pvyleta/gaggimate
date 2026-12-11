// Unit tests: the link-loss stop's steps on shared state (fork/lib/gm_hooks/src/GmLinkWatch.h), which
// GaggiMateController::loop(), handlePing() and handlePingTimeout() call.
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_link_watch.

#include <unity.h>

#include <atomic>
#include <limits>
#include <stddef.h>

#include <GaggiMateComm.h>
#include <GmLinkWatch.h>

namespace {

// PING_TIMEOUT_SECONDS: GaggiMateController.h cannot be included on the host, so the STM32 build pins the constant to this
// value with a static_assert in fork/stm32/app/gm_controller_hooks.cpp.
constexpr double LIMIT_S = 20.0;
constexpr unsigned long MAX = std::numeric_limits<unsigned long>::max();

// The controller's error codes, as GaggiMateController keeps them in its atomic error state.
constexpr size_t NONE = ERROR_CODE_NONE;
constexpr size_t RUNAWAY = ERROR_CODE_RUNAWAY;
constexpr size_t TIMEOUT = ERROR_CODE_TIMEOUT;

std::atomic<unsigned long> lastPing{0};

bool timedOutAt(unsigned long ping, unsigned long now) {
    lastPing = ping;
    return link_watch::timedOut(lastPing, [now] { return now; }, LIMIT_S);
}

// The limit stays where it was: whole seconds above 20, so 21 s after the last ping.
void test_limit_is_21_whole_seconds() {
    TEST_ASSERT_FALSE(timedOutAt(1000, 1000));
    TEST_ASSERT_FALSE(timedOutAt(1000, 1000 + 20999));
    TEST_ASSERT_TRUE(timedOutAt(1000, 1000 + 21000));
    TEST_ASSERT_TRUE(timedOutAt(1000, 1000 + 600000));
}

// The link drops just before millis() wraps. The old comparison (lastPingTime < now) stayed false after the wrap until
// millis() passed the last ping again, 49.7 days later.
void test_times_out_across_the_wrap() {
    const unsigned long ping = MAX - 5000;
    TEST_ASSERT_FALSE(timedOutAt(ping, ping + 20999)); // wrapped: 15998
    TEST_ASSERT_TRUE(timedOutAt(ping, ping + 21000));
    TEST_ASSERT_TRUE(timedOutAt(ping, ping + 60000));
    // The ping in the last millisecond before the wrap: millis() 0 is 1 ms after it.
    TEST_ASSERT_FALSE(timedOutAt(MAX, 20998));
    TEST_ASSERT_TRUE(timedOutAt(MAX, 20999));
}

// A ping lands on the comms task right after the loop reads the clock, so it is newer than that reading. Read in that
// order, the unsigned difference wraps to a huge age and stops the machine for nothing; the last ping must be read first.
void test_a_ping_newer_than_the_clock_reading_is_no_timeout() {
    const unsigned long now = 100000;
    lastPing = now - 2000; // the module's last ping, 2 s ago
    const bool timedOut = link_watch::timedOut(
        lastPing,
        [now] {
            lastPing = now + 1; // the next ping, on the comms task, just after this reading
            return now;
        },
        LIMIT_S);
    TEST_ASSERT_FALSE(timedOut);
}

// The same around the wrap: the clock reads just before it, the ping lands just after.
void test_a_ping_newer_than_the_clock_reading_across_the_wrap() {
    lastPing = MAX - 2000;
    const bool timedOut = link_watch::timedOut(
        lastPing,
        [] {
            lastPing = 1;
            return MAX;
        },
        LIMIT_S);
    TEST_ASSERT_FALSE(timedOut);
}

// An error state on which the thermocouple task latches its fault right after the first access. Its compare-and-set is
// one access, as std::atomic's is; a read followed by a write is two, and the fault lands between them.
struct TrippedError {
    size_t value;
    bool tripped = false;

    void tripAfterAccess() {
        if (!tripped) {
            tripped = true;
            value = RUNAWAY;
        }
    }
    size_t load() {
        const size_t read = value;
        tripAfterAccess();
        return read;
    }
    operator size_t() { return load(); }
    void store(size_t v) {
        value = v;
        tripAfterAccess();
    }
    TrippedError &operator=(size_t v) {
        store(v);
        return *this;
    }
    bool compare_exchange_strong(size_t &expected, size_t desired) {
        const bool swapped = value == expected;
        if (swapped)
            value = desired;
        else
            expected = value;
        tripAfterAccess();
        return swapped;
    }
};

void test_a_ping_clears_the_timeout() {
    std::atomic<size_t> error{TIMEOUT};
    TEST_ASSERT_TRUE(link_watch::clearTimeout(error, TIMEOUT, NONE));
    TEST_ASSERT_EQUAL(NONE, error.load());
}

void test_a_ping_leaves_a_latched_fault() {
    std::atomic<size_t> error{RUNAWAY};
    TEST_ASSERT_FALSE(link_watch::clearTimeout(error, TIMEOUT, NONE));
    TEST_ASSERT_EQUAL(RUNAWAY, error.load());
    std::atomic<size_t> healthy{NONE};
    TEST_ASSERT_FALSE(link_watch::clearTimeout(healthy, TIMEOUT, NONE));
    TEST_ASSERT_EQUAL(NONE, healthy.load());
}

// The fault latches while a ping clears the timeout: it must not be cleared with it.
void test_a_fault_latched_while_a_ping_clears_the_timeout_stays() {
    TrippedError error{TIMEOUT};
    link_watch::clearTimeout(error, TIMEOUT, NONE);
    TEST_ASSERT_TRUE(error.tripped);
    TEST_ASSERT_EQUAL(RUNAWAY, error.value);
}

void test_the_timeout_is_raised_once() {
    std::atomic<size_t> error{NONE};
    TEST_ASSERT_TRUE(link_watch::raiseTimeout(error, NONE, TIMEOUT));
    TEST_ASSERT_EQUAL(TIMEOUT, error.load());
    TEST_ASSERT_FALSE(link_watch::raiseTimeout(error, NONE, TIMEOUT)); // the next loop passes: no second disconnect
    TEST_ASSERT_EQUAL(TIMEOUT, error.load());
}

void test_the_timeout_leaves_a_latched_fault() {
    std::atomic<size_t> error{RUNAWAY};
    TEST_ASSERT_FALSE(link_watch::raiseTimeout(error, NONE, TIMEOUT));
    TEST_ASSERT_EQUAL(RUNAWAY, error.load());
}

// The fault latches while the loop raises the timeout: the timeout must not overwrite it, or the next ping would clear it.
void test_a_fault_latched_while_the_timeout_is_raised_stays() {
    TrippedError error{NONE};
    link_watch::raiseTimeout(error, NONE, TIMEOUT);
    TEST_ASSERT_TRUE(error.tripped);
    TEST_ASSERT_EQUAL(RUNAWAY, error.value);
}

} // namespace

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_limit_is_21_whole_seconds);
    RUN_TEST(test_times_out_across_the_wrap);
    RUN_TEST(test_a_ping_newer_than_the_clock_reading_is_no_timeout);
    RUN_TEST(test_a_ping_newer_than_the_clock_reading_across_the_wrap);
    RUN_TEST(test_a_ping_clears_the_timeout);
    RUN_TEST(test_a_ping_leaves_a_latched_fault);
    RUN_TEST(test_a_fault_latched_while_a_ping_clears_the_timeout_stays);
    RUN_TEST(test_the_timeout_is_raised_once);
    RUN_TEST(test_the_timeout_leaves_a_latched_fault);
    RUN_TEST(test_a_fault_latched_while_the_timeout_is_raised_stays);
    return UNITY_END();
}
