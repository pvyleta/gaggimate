#pragma once
// What the pump put back between the opening and the shutting of the wand's knob, for the display's log (#86). The readings
// around it are MachineLog's. How to read the lines: fork/docs/architecture/display-log.md.
#include "SteamRefill.h"

#include <algorithm>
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
        started = inSteam;
        if (open == wasOpen)
            return nullptr;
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

  private:
    bool started = false;
    bool wasOpen = false;
    float ml = 0.0f;
    uint32_t lastMs = 0, openedMs = 0;
    char line[120] = "";
};

} // namespace steam_refill
