// The out-of-line part of gm_i2c_recovery_logic.h: when the ADC task recovers the bus. Pure, like the header: the ADC task
// (gm_pressure_guard.cpp) and test/fork/test_i2c_recovery compile the same code. The line sequence, clockFree(), is a template
// over the glue's lines and stays in the header.
#include "gm_i2c_recovery_logic.h"

namespace i2c_recovery {

bool Monitor::step(bool failed, bool delivered, int64_t nowUs) {
    if (delivered) {
        _failures = 0;
        _episode = 0;
    }
    if (!failed)
        return false;
    if (_failures < FAILURES_BEFORE_RECOVERY)
        ++_failures;
    if (_failures < FAILURES_BEFORE_RECOVERY)
        return false;
    return _total == 0 || nowUs - _lastUs >= static_cast<int64_t>(waitMs()) * 1000;
}

void Monitor::recovered(int64_t nowUs) {
    _failures = 0;
    _lastUs = nowUs;
    if (_episode < UINT32_MAX)
        ++_episode;
    if (_total < UINT32_MAX)
        ++_total;
}

uint32_t Monitor::waitMs() const {
    uint32_t wait = FIRST_RETRY_MS;
    for (uint32_t i = 1; i < _episode && wait < LONGEST_RETRY_MS; ++i)
        wait *= 2;
    return wait < LONGEST_RETRY_MS ? wait : LONGEST_RETRY_MS;
}

} // namespace i2c_recovery
