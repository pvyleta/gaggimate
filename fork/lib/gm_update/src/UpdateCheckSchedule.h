#ifndef GM_UPDATE_CHECK_SCHEDULE_H
#define GM_UPDATE_CHECK_SCHEDULE_H

#include <stdint.h>

// Fork (pvyleta/gaggimate), used with GM_OTA_CHECK_RETRY: when the module asks GitHub for the latest release (#294).
// Upstream's WebUIPlugin checks every 30 minutes, timed from the moment the web server starts, so after a restart the web
// UI's Update stays grey for half an hour, and a check that found nothing waits another 30 minutes. Here the first check
// runs a few seconds after Wi-Fi connects, and a check that found no version is retried after 30 s, then twice as
// long each time up to the regular interval. Times are millis() values: a uint32_t that rolls over after 49 days, so
// every comparison subtracts. Pure, no Arduino: test/fork/test_update_check_schedule.
namespace gm_update_check {

// Long enough for DNS and the first connections to settle after the network comes up.
constexpr uint32_t FIRST_CHECK_DELAY_MS = 5UL * 1000;
constexpr uint32_t FIRST_RETRY_MS = 30UL * 1000;
// Upstream's UPDATE_CHECK_INTERVAL: the wait after a check that found a version, and the longest wait after one that did not.
constexpr uint32_t REGULAR_INTERVAL_MS = 30UL * 60 * 1000;

class Schedule {
  public:
    // Wi-Fi connected, at boot or after a drop. Without a version yet, check soon and start the retries over; with one,
    // keep the regular interval. The version is the last one found, so retries run only until a check first finds one.
    void networkUp(uint32_t now, bool versionKnown) {
        if (versionKnown) {
            return;
        }
        from = now;
        wait = FIRST_CHECK_DELAY_MS;
        retry = FIRST_RETRY_MS;
    }

    // Someone asked for a check (the web UI's Save Channel & Refresh): the next loop runs it.
    void checkNow() { wait = 0; }

    bool due(uint32_t now) const { return now - from >= wait; }

    // A check ran. A version found waits the regular interval; none found retries sooner, backing off.
    void checked(uint32_t now, bool versionFound) {
        from = now;
        if (versionFound) {
            wait = REGULAR_INTERVAL_MS;
            retry = FIRST_RETRY_MS;
            return;
        }
        wait = retry;
        retry = retry >= REGULAR_INTERVAL_MS / 2 ? REGULAR_INTERVAL_MS : retry * 2;
    }

    uint32_t waitMs() const { return wait; }

  private:
    uint32_t from = 0;
    uint32_t wait = FIRST_CHECK_DELAY_MS;
    uint32_t retry = FIRST_RETRY_MS;
};

} // namespace gm_update_check

#endif
