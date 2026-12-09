#pragma once
// STM32 port: the zero-cross watchdog of the pump's gate (docs/fork/STM32-PORT.md section 16). The rules are in
// gm_zero_cross_logic.h; src/controller/stm32_zero_cross.cpp runs them:
// - PSM's onPSMInterrupt() hook, at every edge PSM accepts, restarts the watchdog, and keeps PSM's level at 0 once a fault is
//   latched.
// - The FreeRTOS tick hook, every millisecond, cuts the gate (drives PA1 low through its GPIO register) when the zero-cross is
//   lost, and raises the fault.
// - The loop task (src/controller/main.cpp) takes the fault and calls GaggiMateController::zeroCrossShutdown(), which stops the
//   other outputs and reports ERROR_CODE_ZERO_CROSS to the module, latched until a restart.
// DimmedPump holds its PSM as a WatchedPsm, so the watchdog knows whether the pump is asked to run, and an off command
// (DimmedPump::setPower with level 0) drives the gate low at once instead of at the next edge.
//
// For C++ translation units of env:controller-stm32-blackpill only; callers guard it with GM_PLATFORM_STM32.
#include "PSM.h"
#include "gm_zero_cross_logic.h"

// The pump's PSM level is above 0 (on) or not. Any task; one store.
void gm_zero_cross_demand(bool on);

// Drives the gate low now. For a task whose PSM level is already 0, so the next edge keeps it low.
void gm_pump_gate_off();

// True once after the watchdog raised its fault, which it then logs with what it saw. For the loop task.
bool gm_zero_cross_take_fault();

namespace zero_cross {

// PSM, with its level shown to the watchdog. set() hides PSM's, so every _psm.set() in DimmedPump goes through it.
class WatchedPsm : public PSM {
  public:
    using PSM::PSM;

    void set(unsigned int value) {
        PSM::set(value);
        _level = value;
        gm_zero_cross_demand(value > 0); // PSM keeps min(value, range), and the range is above 0: on exactly when PSM is
    }

    // With level 0, drive the gate low now rather than at the next edge, which may never come.
    void cutGateIfOff() {
        if (_level == 0)
            gm_pump_gate_off();
    }

  private:
    unsigned int _level = 0;
};

} // namespace zero_cross
