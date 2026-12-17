#ifndef UPDATECHECKSCHEDULE_H
#define UPDATECHECKSCHEDULE_H

#include <cstdint>

// When WebUIPlugin asks GitHub for the latest release: shortly after the network comes up, then every
// UPDATE_CHECK_INTERVAL. Until a check has found a version, a failed one is retried sooner, backing off to the regular
// interval. Times are millis(); every comparison subtracts, so the rollover after 49 days is harmless.
constexpr uint32_t UPDATE_CHECK_INTERVAL = 30UL * 60 * 1000;
// Gives DNS and the first connections a moment after the network comes up.
constexpr uint32_t UPDATE_CHECK_FIRST_DELAY = 5UL * 1000;
constexpr uint32_t UPDATE_CHECK_FIRST_RETRY = 30UL * 1000;

class UpdateCheckSchedule {
  public:
    // On every network connect. Without a version yet, check soon and start the back-off over; with one, keep the
    // regular interval.
    void networkUp(uint32_t now, bool versionKnown) {
        if (versionKnown)
            return;
        from = now;
        wait = UPDATE_CHECK_FIRST_DELAY;
        retry = UPDATE_CHECK_FIRST_RETRY;
    }

    void checkNow() { wait = 0; }

    bool due(uint32_t now) const { return now - from >= wait; }

    void checked(uint32_t now, bool versionKnown) {
        from = now;
        if (versionKnown) {
            wait = UPDATE_CHECK_INTERVAL;
            retry = UPDATE_CHECK_FIRST_RETRY;
            return;
        }
        wait = retry;
        retry = retry >= UPDATE_CHECK_INTERVAL / 2 ? UPDATE_CHECK_INTERVAL : retry * 2;
    }

    uint32_t waitMs() const { return wait; }

  private:
    uint32_t from = 0;
    uint32_t wait = UPDATE_CHECK_FIRST_DELAY;
    uint32_t retry = UPDATE_CHECK_FIRST_RETRY;
};

#endif // UPDATECHECKSCHEDULE_H
