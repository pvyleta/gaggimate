#pragma once
#include <atomic>
#include <cstdint>

// Lets a busy task give a processor core's idle task a turn. Serving page after page keeps core 0 busy with Wi-Fi, lwIP and
// AsyncTCP; if its idle task gets no turn for 5 s, the task watchdog restarts the display.
class IdleTurn {
  public:
    static constexpr uint32_t OVERDUE_MS = 500;  // how long the idle task may go without a turn
    static constexpr uint32_t MAX_WAIT_MS = 250; // one wait at most, so that a page still loads if another task holds the core

    void taken(uint32_t now) { last.store(now, std::memory_order_relaxed); }

    // Returns at once while the idle task gets its turns, else sleeps until it has had one.
    template <typename Now, typename Sleep> void wait(Now now, Sleep sleepOneTick) const {
        const uint32_t start = now();
        while (now() - last.load(std::memory_order_relaxed) > OVERDUE_MS && now() - start < MAX_WAIT_MS)
            sleepOneTick();
    }

  private:
    std::atomic<uint32_t> last{0};
};
