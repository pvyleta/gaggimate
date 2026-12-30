// The out-of-line part of gm_task_watchdog_logic.h: the supervisor's check of the marks. Pure, like the header: the supervisor
// (gm_task_watchdog.cpp) and test/fork/test_task_watchdog compile the same code.
#include "gm_task_watchdog_logic.h"

namespace task_watchdog {

uint8_t Checker::check(uint32_t now, const uint32_t (&marks)[TASK_COUNT]) {
    if (!_started && marks[TASK_LOOP] != NEVER) {
        _started = true;
        _startedTick = now; // fixed from here on: later loop marks must not extend the others' grace
    }
    for (uint8_t task = 0; task < TASK_COUNT; ++task) {
        bool stalled;
        if (marks[task] != NEVER)
            stalled = olderThan(now, marks[task], _timeouts[task]);
        else if (_started)
            stalled = olderThan(now, _startedTick, _timeouts[task]);
        else
            stalled = olderThan(now, _startTick, _startupBudget);
        if (stalled)
            return task;
    }
    return TASK_COUNT;
}

} // namespace task_watchdog
