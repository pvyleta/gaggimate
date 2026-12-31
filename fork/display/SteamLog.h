#pragma once
// What a steaming looked like, for the display's log (#86): one reading a second while the machine is in Steam, and what the
// pump put back between the opening and the shutting of the wand's knob. Without it a steaming leaves no trace, because
// only shots are saved. How to read the lines: fork/docs/architecture/display-log.md.
#include "SteamRefill.h"

#include <cstdint>
#include <cstdio>

namespace steam_refill {

class Log {
  public:
    // Call it on every pass of the control loop. Returns a line to log, or nullptr. The line is valid until the next call.
    const char *update(const Readings &now, bool inSteam, bool open, uint32_t nowMs) {
        const float dt = started ? std::min(static_cast<float>(nowMs - lastMs) / 1000.0f, 1.0f) : 0.0f;
        lastMs = nowMs;
        open = open && inSteam;
        if (wasOpen)
            ml += now.pumpMlPerS * dt;
        if (!inSteam) {
            started = false;
            if (!wasOpen)
                return count > 0 ? readings() : nullptr;
        } else if (count < PER_LINE && (!started || nowMs - sampledMs >= SAMPLE_EVERY_MS)) {
            sampledMs = nowMs;
            length += std::snprintf(samples + length, sizeof(samples) - length, " %.2f/%.1f/%.0f/%.2f", now.pressureBar,
                                    now.tempC, now.heaterPercent, now.pumpMlPerS);
            length = std::min(length, sizeof(samples) - 1);
            count++;
            started = true;
        }
        if (open != wasOpen) {
            wasOpen = open;
            if (open) {
                openedMs = nowMs;
                ml = 0.0f;
                std::snprintf(line, sizeof(line), "Steam wand open: %.2f bar, %.1f C", now.pressureBar, now.tempC);
            } else {
                std::snprintf(line, sizeof(line), "Steam wand shut after %.0f s: %.2f bar, %.1f C, %.1f ml put back",
                              static_cast<float>(nowMs - openedMs) / 1000.0f, now.pressureBar, now.tempC, ml);
            }
            return line;
        }
        return count >= PER_LINE ? readings() : nullptr;
    }

  private:
    static constexpr uint32_t SAMPLE_EVERY_MS = 1000;
    static constexpr int PER_LINE = 5;

    bool started = false;
    bool wasOpen = false;
    float ml = 0.0f;
    uint32_t lastMs = 0, sampledMs = 0, openedMs = 0;
    int count = 0;
    size_t length = 0;
    char samples[200] = "";
    char line[220] = "";

    const char *readings() {
        std::snprintf(line, sizeof(line), "Steam bar/C/heater %%/pump ml/s:%s", samples);
        count = 0;
        length = 0;
        return line;
    }
};

} // namespace steam_refill
