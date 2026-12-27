#pragma once
#include <cmath>
#include <cstdio>
#include <initializer_list>

// The `boilerStep` setting as text: "delay,lag,rate" (seconds, seconds, C/s) from the PID autotune, or empty when no
// autotune has measured the boiler. A settings file carries it to another display on the same machine. The heater-rise
// window that the controller makes of it stays within its own limits (heater_rise_guard::windowMsFor()).
// Pure, no Arduino: test/fork/test_boiler_step_text.
namespace BoilerStepText {

inline bool valid(const char *text) {
    if (text == nullptr)
        return false;
    if (text[0] == '\0')
        return true;
    float delayS = 0.0f;
    float lagS = 0.0f;
    float rateCPerS = 0.0f;
    char rest = '\0';
    if (std::sscanf(text, "%f,%f,%f%c", &delayS, &lagS, &rateCPerS, &rest) != 3)
        return false;
    for (const float value : {delayS, lagS, rateCPerS}) {
        if (!std::isfinite(value) || value <= 0.0f)
            return false;
    }
    return true;
}

} // namespace BoilerStepText
