#pragma once
// STM32 port: the pure parts of the bring-up diagnostics (gm_diag.h, gm_diag.cpp), free of FreeRTOS and
// Arduino so that test/fork/test_diag_logic can run them on the host: a bounded text builder for the log lines, the scan that
// measures how much of the main stack was never used, the per-second rate, and the ages of the task watchdog's marks.
#include <stddef.h>
#include <stdint.h>

#include "gm_task_watchdog_logic.h"

namespace gm_diag_logic {

// Written over the main (interrupt) stack at start-up; see gm_diag_paint_main_stack().
inline constexpr uint32_t MSP_PATTERN = 0xDEADC0DEu;

// How many bytes, counted from the low end of [low, low + words), still hold `pattern`. The stack grows down from the high
// end, so this is how far it has never come: the margin left before it would run into whatever lies below.
inline uint32_t untouchedBytes(const volatile uint32_t *low, uint32_t words, uint32_t pattern) {
    uint32_t n = 0;
    while (n < words && low[n] == pattern)
        ++n;
    return n * 4u;
}

// Events per second, rounded to the nearest, from a counter's change over `elapsedMs`. 0 if no time has passed.
constexpr uint32_t perSecond(uint32_t delta, uint32_t elapsedMs) {
    return elapsedMs == 0 ? 0u : static_cast<uint32_t>((static_cast<uint64_t>(delta) * 1000u + elapsedMs / 2u) / elapsedMs);
}

// How old a task watchdog mark is at `now`, in ticks: what the supervisor compares with the task's timeout. 0 for a slot never
// marked, and for a mark newer than `now`, made between the read of the slot and the read of the clock.
constexpr uint32_t markAge(uint32_t now, uint32_t mark) {
    return mark == task_watchdog::NEVER || static_cast<int32_t>(now - mark) < 0 ? 0u : now - mark;
}

// The oldest each mark was seen over a run of samples. The marks stay plain stores (gm_task_watchdog.h), so the gap between two
// marks is measured from outside: a mark's age just before the next mark is that gap, and a sample every few ticks sees it to
// within one sample period. Used by one task only.
class MarkAges {
  public:
    // marks: a copy of the slots, taken before `now` was read.
    void sample(uint32_t now, const uint32_t (&marks)[task_watchdog::TASK_COUNT]) {
        for (uint8_t task = 0; task < task_watchdog::TASK_COUNT; ++task) {
            const uint32_t age = markAge(now, marks[task]);
            if (age > _oldest[task])
                _oldest[task] = age;
        }
    }

    // The oldest age of `task`'s mark seen since the last take(), and start over.
    uint32_t take(uint8_t task) {
        const uint32_t oldest = _oldest[task];
        _oldest[task] = 0;
        return oldest;
    }

  private:
    uint32_t _oldest[task_watchdog::TASK_COUNT] = {};
};

// The label a task gets in the log: the part of its name before "::" (the controller names its tasks Class::loop), at most
// MAX_LABEL characters, anything that is not a printable non-space ASCII character replaced by '_' so that a line stays one
// key=value pair per token. `out` holds MAX_LABEL + 1 characters.
inline constexpr size_t MAX_LABEL = 10;
inline void taskLabel(const char *name, char (&out)[MAX_LABEL + 1]) {
    size_t n = 0;
    while (name != nullptr && name[n] != '\0' && n < MAX_LABEL && !(name[n] == ':' && name[n + 1] == ':')) {
        const char c = name[n];
        out[n] = (c > ' ' && c < 0x7f) ? c : '_';
        ++n;
    }
    out[n] = '\0';
}

// Text built into a caller's buffer. It never writes past the buffer: what does not fit is dropped and truncated() says so.
// The buffer always holds a NUL-terminated string. Integers only (no printf, so no float support and no stack to speak of).
class Line {
  public:
    Line(char *buffer, size_t capacity) : _buf(buffer), _cap(capacity) { clear(); }

    void clear() {
        _len = 0;
        _truncated = false;
        if (_cap > 0)
            _buf[0] = '\0';
    }
    Line &chr(char c) {
        if (_len + 1 < _cap) {
            _buf[_len++] = c;
            _buf[_len] = '\0';
        } else {
            _truncated = true;
        }
        return *this;
    }
    Line &str(const char *s) {
        while (*s != '\0')
            chr(*s++);
        return *this;
    }
    Line &u32(uint32_t value) {
        char digits[10];
        size_t n = 0;
        do {
            digits[n++] = static_cast<char>('0' + value % 10u);
            value /= 10u;
        } while (value != 0);
        while (n > 0)
            chr(digits[--n]);
        return *this;
    }
    // " key=value"
    Line &field(const char *key, uint32_t value) { return chr(' ').str(key).chr('=').u32(value); }
    // " key=a/b"
    Line &field(const char *key, uint32_t a, uint32_t b) { return chr(' ').str(key).chr('=').u32(a).chr('/').u32(b); }

    size_t size() const { return _len; }
    bool truncated() const { return _truncated; }
    const char *c_str() const { return _buf; }

  private:
    char *_buf;
    size_t _cap;
    size_t _len = 0;
    bool _truncated = false;
};

} // namespace gm_diag_logic
