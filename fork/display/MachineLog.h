#ifndef MACHINE_LOG_H
#define MACHINE_LOG_H

// The machine's readings for the display's log, so that a question about a past shot, steaming or heat-up can be answered
// later (#669). How to read the lines: fork/docs/architecture/display-log.md. No hardware here: test/fork/test_display_log.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace gm {

struct MachineReading {
    const char *mode; // its name: compared by address, so always the same literal
    bool standby;     // heater off, nothing happens
    bool running;     // a shot, a flush, steam or water
    float tempC;      // as shown
    float targetC;    // as shown
    float setpointC;  // what the controller was sent: with the Temperature Offset and the group's warm-up
    float heaterPercent;
    float pressureBar;
    float pumpPercent;
    float pumpMlPerS;
};

// One reading a second while something runs and for a minute after, when the boiler overshoots; every 10 s while the machine is
// on, once a minute in Standby.
class MachineLog {
  public:
    static constexpr uint32_t RUNNING_MS = 1000;
    static constexpr uint32_t ON_MS = 10000;
    static constexpr uint32_t STANDBY_MS = 60000;
    static constexpr uint32_t AFTER_MS = 60000;
    static constexpr int PER_LINE = 6;

    // Call it often. Returns a line to log, or nullptr. The line is valid until the next call.
    const char *update(const MachineReading &now, uint32_t nowMs) {
        if (count > 0 && (now.mode != mode || now.running != running))
            return finish();
        if (now.running) {
            ran = true;
            ranMs = nowMs;
        } else if (ran && nowMs - ranMs >= AFTER_MS) {
            ran = false;
        }
        const uint32_t every = ran ? RUNNING_MS : now.standby ? STANDBY_MS : ON_MS;
        if (sampled && now.mode == mode && now.running == running && nowMs - sampledMs < every)
            return nullptr;
        // The line has one rate and one pair of targets
        if (count > 0 && (every != everyMs || differs(now.targetC, targetC) || differs(now.setpointC, setpointC)))
            return finish();
        sampled = true;
        sampledMs = nowMs;
        everyMs = every;
        mode = now.mode;
        running = now.running;
        targetC = now.targetC;
        setpointC = now.setpointC;
        length += static_cast<size_t>(
            std::max(0, std::snprintf(samples + length, sizeof(samples) - length, " %.1f/%.0f/%.2f/%.0f/%.2f", now.tempC,
                                      now.heaterPercent, now.pressureBar, now.pumpPercent, now.pumpMlPerS)));
        length = std::min(length, sizeof(samples) - 1);
        return ++count >= PER_LINE ? finish() : nullptr;
    }

    // The readings that wait for a full line, or nullptr: when the controller's link is lost.
    const char *flush() {
        sampled = false;
        return count > 0 ? finish() : nullptr;
    }

  private:
    bool sampled = false;
    bool ran = false;
    bool running = false;
    const char *mode = nullptr;
    float targetC = 0.0f, setpointC = 0.0f;
    uint32_t sampledMs = 0, ranMs = 0, everyMs = 0;
    int count = 0;
    size_t length = 0;
    char samples[180] = "";
    char line[250] = "";

    static bool differs(float a, float b) { return std::fabs(a - b) >= 0.05f; } // the line shows one decimal

    const char *finish() {
        std::snprintf(line, sizeof(line), "%s%s, %lu s, target %.1f (%.1f), C/heater/bar/pump/ml/s:%s", mode,
                      running ? " on" : "", static_cast<unsigned long>(everyMs / 1000), targetC, setpointC, samples);
        count = 0;
        length = 0;
        return line;
    }
};

// Picks the warnings and errors out of the controller's log, "[ms][W][tag] text", which arrives in pieces. One that comes again
// within a minute is left out: some are written several times a second.
class WarningPicker {
  public:
    static constexpr uint32_t AGAIN_MS = 60000;

    // Calls use(const char *line) for each, without the line's end.
    template <typename Use> void take(const char *text, size_t size, uint32_t nowMs, Use use) {
        for (size_t i = 0; i < size; ++i) {
            const char c = text[i];
            if (c == '\n') {
                line[length] = '\0';
                if (isWarning() && isNew(nowMs))
                    use(static_cast<const char *>(line));
                length = 0;
            } else if (c != '\r' && length < sizeof(line) - 1) {
                line[length++] = c;
            }
        }
    }

  private:
    struct Seen {
        uint32_t hash = 0; // 0: free
        uint32_t atMs = 0;
    };
    Seen seen[8];
    char line[200];
    size_t length = 0;

    const char *afterTime() const {
        const char *at = line;
        if (*at != '[')
            return nullptr;
        do
            ++at;
        while (std::isdigit(static_cast<unsigned char>(*at)));
        return *at == ']' ? at + 1 : nullptr;
    }

    bool isWarning() const {
        const char *level = afterTime();
        return level != nullptr && (std::strncmp(level, "[W]", 3) == 0 || std::strncmp(level, "[E]", 3) == 0);
    }

    bool isNew(uint32_t nowMs) {
        uint32_t hash = 2166136261u; // FNV-1a of the line without its time
        for (const char *c = afterTime(); *c != '\0'; ++c)
            hash = (hash ^ static_cast<unsigned char>(*c)) * 16777619u;
        hash = std::max<uint32_t>(hash, 1);
        Seen *oldest = &seen[0];
        for (Seen &entry : seen) {
            if (entry.hash == hash) {
                if (nowMs - entry.atMs < AGAIN_MS)
                    return false;
                entry.atMs = nowMs;
                return true;
            }
            if (oldest->hash != 0 && (entry.hash == 0 || nowMs - entry.atMs > nowMs - oldest->atMs))
                oldest = &entry;
        }
        *oldest = {hash, nowMs};
        return true;
    }
};

// When the display writes its own state (time, Wi-Fi, memory): when the mode or the Wi-Fi changes, every minute without the home
// Wi-Fi, else every 5 minutes, and every 10 in Standby.
class StateTimer {
  public:
    bool isDue(uint32_t nowMs, int mode, bool standby, bool joined, bool ownNetwork) {
        const int state = mode * 4 + (joined ? 2 : 0) + (ownNetwork ? 1 : 0);
        const uint32_t every = !joined ? 60000 : standby ? 600000 : 300000;
        if (state == loggedState && nowMs - loggedMs < every)
            return false;
        loggedState = state;
        loggedMs = nowMs;
        return true;
    }

  private:
    int loggedState = -1;
    uint32_t loggedMs = 0;
};

} // namespace gm

#endif // MACHINE_LOG_H
