#pragma once
#include <cmath>
#include <cstdlib>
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
    for (const char separator : {',', ',', '\0'}) {
        char *end = nullptr;
        const float value = std::strtof(text, &end);
        if (end == text || *end != separator || !std::isfinite(value) || value <= 0.0f)
            return false;
        text = end + 1;
    }
    return true;
}

} // namespace BoilerStepText
