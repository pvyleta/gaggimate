#ifndef IDLE_CLOCK_H
#define IDLE_CLOCK_H

#include <atomic>
#include <cstdint>

// When the drinks UI shows its clock while the machine stays on and hot (#604): once nobody has touched the display and
// nothing has run for this long (Petr, 2026-12-29). The heating's own standby time does not depend on it, nor it on that
// one. Pure, no Arduino: test/fork/test_idle_clock.
namespace idle_clock {

constexpr uint32_t kShowAfterMs = 10u * 60u * 1000u;

#ifdef GAGGIMATE_SIM
// The simulator's tests shorten the time through /sim/clock.
inline std::atomic<uint32_t> &simShowAfterMs() {
    static std::atomic<uint32_t> ms{kShowAfterMs};
    return ms;
}
#endif

inline uint32_t showAfterMs() {
#ifdef GAGGIMATE_SIM
    return simShowAfterMs();
#else
    return kShowAfterMs;
#endif
}

struct Input {
    uint32_t touchIdleMs = 0;   // since the last touch of the display
    uint32_t machineIdleMs = 0; // since a process ran, or the mode, a target or the drink changed
    bool touching = false;      // a finger is on the display now
    bool running = false;       // a process runs
    bool hasTime = false;       // there is a time to show
};

class Tracker {
  public:
    bool update(const Input &in) {
        const uint32_t after = showAfterMs();
        if (in.running || !in.hasTime || in.machineIdleMs < after)
            _on = false;
        else if (in.touchIdleMs >= after)
            _on = true;
        else if (!in.touching) // the touch that ends the clock ends on it, not on a button of the screen under it
            _on = false;
        return _on;
    }
    bool on() const { return _on; }

  private:
    bool _on = false;
};

} // namespace idle_clock

#endif // IDLE_CLOCK_H
