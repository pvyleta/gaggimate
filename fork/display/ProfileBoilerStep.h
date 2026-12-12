#ifndef PROFILE_BOILER_STEP_H
#define PROFILE_BOILER_STEP_H

#include <cstring>
#include <initializer_list>

// The boiler step response (dead time, lag, rise at full power) that the heater-rise check's window comes from, for a
// machine profile whose boiler no autotune has measured yet. The controller turns it into a window with
// heater_rise_guard::windowMsFor(); without one it waits its longest, 45 s. The module sends it in place of an empty
// `boilerStep` setting, so an autotune's own measurement always wins.
//
// The values are deliberately slow, so that the check almost never trips on a healthy boiler: they give 35 s, against
// estimated windows of 20 to 30 s for these boilers (#358, ADR 44). They are not measurements. The owner's Gaggia Classic
// measured 9 s, 4.6 s and 1.48 C/s, a 20.9 s window. Profiles not listed (the Rancilio Silvia, the DeLonghi ECP, the dual
// boilers) keep 45 s: a slow boiler or a sensor far from the heat leaves nothing to gain safely.
// Pure, no Arduino: test/fork/test_profile_boiler_step.
namespace ProfileBoilerStep {

struct Step {
    float delayS;
    float lagS;
    float rateCPerS;
};

// 1.3 * 14 s + 2 * 8.5 s = 35.2 s, the window's floor, above 14 s + 3 * 3 C / (1 C/s) = 23 s.
constexpr Step kSmallFastBoiler{14.0f, 8.5f, 1.0f};

// The step for the machine profile with this id; false for a profile without one.
inline bool forProfile(const char *id, Step &step) {
    if (id == nullptr)
        return false;
    // Aluminium boilers of 80 to 100 ml (the E24's brass one holds about 130 ml) at 1200 to 1300 W, and the Dedica's
    // aluminium thermoblock at 1300 W.
    for (const char *known : {"gaggia-classic", "gaggia-classic-pro", "delonghi-dedica"}) {
        if (std::strcmp(id, known) == 0) {
            step = kSmallFastBoiler;
            return true;
        }
    }
    return false;
}

} // namespace ProfileBoilerStep

#endif // PROFILE_BOILER_STEP_H
