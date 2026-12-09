#pragma once
// STM32 port: the decisions of the task watchdog (gm_task_watchdog.h, src/controller/stm32_task_watchdog.cpp), kept free of
// FreeRTOS and Arduino so that the host tests in test/test_task_watchdog can run them. Times are FreeRTOS ticks, which are
// milliseconds in this build (stm32_task_watchdog.cpp checks configTICK_RATE_HZ).
//
// Each checked task stores the tick count in its slot as it runs (a mark), normally once per pass and from inside
// long-running control loops. The supervisor takes a copy of the slots every CHECK_PERIOD_MS and calls check(). A task is
// stalled when:
// - it has marked, and its last mark is older than its timeout; this holds from its first mark on, also during start-up;
// - it has never marked, and either start-up is over (the loop task has marked) and its timeout has passed since then, or
//   start-up is not over and STARTUP_BUDGET_MS has passed since checking began.
// So a task that starts late is not stalled as long as it starts within its timeout of the end of start-up, and a task that
// never starts is caught within STARTUP_BUDGET_MS plus its timeout of boot at the latest.
#include <stdint.h>

namespace task_watchdog {

// The checked tasks, named TASK_* because the CMSIS device header defines ADC as a macro. TASK_LOOP must be first: its
// first mark ends start-up, because by then controller.setup() has returned and has created every other task on the list.
// The list fits the V3 config (GAGGIUINO_V3_STM32: one boiler with a MAX31855, an ADS ADC, a dimmed pump, and the brew and
// steam switches that every config has); a config without one of these tasks would never mark that slot and would stop
// after start-up. New tasks go before TASK_COUNT, so that a record's task number keeps its meaning.
enum Task : uint8_t {
    TASK_LOOP = 0,     // controllerTask in src/controller/main.cpp: GaggiMateController::loop(), with the 20 s link-loss stop
    TASK_HEATER,       // Heater::loopTask: heater PID and the heater pin
    TASK_THERMOCOUPLE, // Max31855Thermocouple::monitorTask: boiler temperature and the thermal-runaway check
    TASK_ADC,          // ADSAdc::loopTask: the pressure readings
    TASK_PUMP,         // DimmedPump::loopTask: pressure control, sets the pump's PSM level
    // DigitalInput::loopTask of the brew and the steam switch (T-83). A dead one switches nothing on, but its rocker could no
    // longer stop a shot or leave Steam mode, so it is watched as well. One slot each, so that a dead one is caught while
    // the other runs on.
    TASK_BREW_SWITCH,
    TASK_STEAM_SWITCH,
    TASK_COUNT
};

// The longest gap allowed between two marks of a task, and between the end of start-up and its first mark. Each is at least
// twice the longest gap the task has in normal running (test/test_task_watchdog checks that), so a busy pass or a burst of log
// output does not stop the machine, and short enough that a heater or pump left switched on by a dead task is switched off
// within about two seconds.
inline constexpr uint32_t TIMEOUT_MS[TASK_COUNT] = {
    2000, // LOOP: one pass is about 250 ms, most of it delay(250)
    2000, // HEATER: PID every 10 ms; autotune marks once per approximately 1 s control cycle
    1000, // THERMOCOUPLE: a pass every 250 ms
    2000, // ADC: a pass per conversion step, about every 2 ms at 500 SPS; with the I2C bus stuck, up to about 1 s (below)
    1000, // PUMP: a pass every 16 or 17 ms (60 Hz pressure control)
    2000, // BREW_SWITCH: a pass every 100 ms (INPUT_CHECK_INTERVAL_MS); no output hangs on it, so the loop's timeout
    2000, // STEAM_SWITCH: the same
};

// Longest gap between marks in normal running, read from the code; only the tests use these, to check the margins above.
// ADC: a pass makes up to five I2C transfers, and the core's twi.c lets each wait up to 100 ms to start and 100 ms to end
// (I2C_TIMEOUT_TICK), so a stuck bus can stretch a pass to about 1 s while the task is alive and counting errors.
// The switches: a pin read, and at a change two log lines and one J1 frame, behind the transport's send lock.
inline constexpr uint32_t LONGEST_PASS_MS[TASK_COUNT] = {250, 1000, 250, 1000, 17, 100, 100};

// From the supervisor's first check to the loop task's first mark: the whole of controller.setup() and one loop pass. That
// is the 5 s boot delay, the hardware check (under 1 s; when it fails, about 8 s more and then a restart), up to 1.2 s
// waiting for an HX711 that is not fitted, 1 s of zero-cross counting and a 250 ms pass: about 8 s on a good board.
inline constexpr uint32_t STARTUP_BUDGET_MS = 15000;

// How often the supervisor checks and reloads the hardware watchdog.
inline constexpr uint32_t CHECK_PERIOD_MS = 100;

// A slot that was never written. mark() never stores it (see there).
inline constexpr uint32_t NEVER = 0;

// The value a task stores as its mark at tick `now`. Bit 0 is forced to 1 so that a mark taken at tick 0, after the
// counter wraps every 49.7 days, does not read as NEVER; the mark is then at most one tick late, which counts as fresher.
constexpr uint32_t mark(uint32_t now) { return now | 1u; }

// True if more than `limit` ticks have passed from `since` to `now`. Signed, so that the counter's wrap does not matter and
// a mark written between the supervisor's read of the slots and its read of the clock (a mark newer than `now`) counts as
// fresh.
constexpr bool olderThan(uint32_t now, uint32_t since, uint32_t limit) {
    return static_cast<int32_t>(now - since) > static_cast<int32_t>(limit);
}

class Checker {
  public:
    // startTick: the tick of the first check, from which STARTUP_BUDGET_MS counts.
    explicit constexpr Checker(uint32_t startTick, const uint32_t (&timeouts)[TASK_COUNT] = TIMEOUT_MS,
                               uint32_t startupBudget = STARTUP_BUDGET_MS)
        : _startTick(startTick), _timeouts(timeouts), _startupBudget(startupBudget) {}

    // marks: a copy of the slots. Returns the first stalled task in list order, or TASK_COUNT if none is.
    uint8_t check(uint32_t now, const uint32_t (&marks)[TASK_COUNT]) {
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

    bool started() const { return _started; }

  private:
    uint32_t _startTick;
    const uint32_t (&_timeouts)[TASK_COUNT];
    uint32_t _startupBudget;
    bool _started = false;
    uint32_t _startedTick = 0;
};

} // namespace task_watchdog
