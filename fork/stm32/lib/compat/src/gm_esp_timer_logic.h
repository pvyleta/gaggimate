#pragma once
// STM32 port: the bookkeeping of the esp_timer stand-in (esp_timer.cpp): which slots are taken, which are armed, when the
// next one is due. Pure, so the host tests include it (test/fork/test_esp_timer_logic). Nothing here locks: the caller
// holds a critical section around every call.
#include <cstddef>
#include <cstdint>

// The type behind esp_timer_handle_t.
struct esp_timer {
    void (*callback)(void *) = nullptr;
    void *arg = nullptr;
    bool used = false;
    bool armed = false;
    int64_t deadline = 0; // microseconds on esp_timer_get_time()'s clock; read only while armed
};

namespace gm_esp_timer {

constexpr int64_t NEVER = INT64_MAX;

template <size_t N> class Table {
  public:
    // A free slot, disarmed, holding callback and arg; nullptr when all N are taken.
    esp_timer *claim(void (*callback)(void *), void *arg) {
        for (size_t i = 0; i < N; ++i) {
            if (_slots[i].used)
                continue;
            _slots[i] = {callback, arg, true, false, 0};
            if (i >= _end)
                _end = i + 1;
            return &_slots[i];
        }
        return nullptr;
    }
    // Slots from here on have never been taken, so a loop over the timers stops here.
    size_t end() const { return _end; }
    esp_timer &at(size_t i) { return _slots[i]; }
    // The earliest deadline of the armed timers, or NEVER.
    int64_t earliest() const {
        int64_t earliest = NEVER;
        for (size_t i = 0; i < _end; ++i) {
            if (_slots[i].armed && _slots[i].deadline < earliest)
                earliest = _slots[i].deadline;
        }
        return earliest;
    }

  private:
    esp_timer _slots[N];
    size_t _end = 0;
};

// Frees the slot for the next claim.
inline void release(esp_timer &timer) { timer = esp_timer{}; }

// If the timer is armed and due, disarms it and hands out what to call, so that the call, made outside the critical section,
// is not changed by a release and a new claim of the slot meanwhile. now() is read only for an armed timer.
template <typename Now> bool takeDue(esp_timer &timer, Now now, void (*&callback)(void *), void *&arg) {
    if (!timer.armed || timer.deadline > now())
        return false;
    timer.armed = false;
    callback = timer.callback;
    arg = timer.arg;
    return true;
}

} // namespace gm_esp_timer
