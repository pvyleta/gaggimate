#pragma once
#include <cstdint>

// Decides whether a display image that boots for the first time after an OTA is kept or rolled back (OtaRollbackPlugin).
// Healthy means the next update can be installed from the web UI: the web server started and the main loop running.
// That holds on the home WiFi and on the access point fallback alike, so a router that is slow to come back after the
// update's restart does not cost a good image; a network stack that never comes up does, as the web server then never
// starts. The controller link is left out: it can be down for reasons that have nothing to do with the image
// (controller unpowered, out of BLE range).
namespace ota_health {

// Kept no earlier than this, so an image that crashes during its first minute still goes back.
static constexpr uint32_t MIN_UPTIME_MS = 60000;
// Rolled back if not healthy by then. A normal start, including the WiFi connect or the fall back to the access point,
// takes far less.
static constexpr uint32_t DEADLINE_MS = 180000;
// The main loop counts as running if it ran this recently.
static constexpr uint32_t LOOP_STALL_MS = 5000;

struct Health {
    bool webServerStarted = false;
    bool loopRunning = false;
};

enum class Fault : uint8_t { NONE, NO_WEB_SERVER, LOOP_STALLED };

inline Fault firstFault(const Health &h) {
    if (!h.webServerStarted)
        return Fault::NO_WEB_SERVER;
    if (!h.loopRunning)
        return Fault::LOOP_STALLED;
    return Fault::NONE;
}

inline const char *faultText(Fault fault) {
    switch (fault) {
    case Fault::NONE:
        return "healthy";
    case Fault::NO_WEB_SERVER:
        return "web server not started";
    case Fault::LOOP_STALLED:
        return "main loop stalled";
    }
    return "unknown";
}

enum class Verdict : uint8_t { WAIT, KEEP, ROLL_BACK };

struct Decision {
    Verdict verdict;
    Fault fault; // why it is not kept yet, or why it is rolled back
};

inline Decision decide(uint32_t uptimeMs, const Health &h) {
    const Fault fault = firstFault(h);
    if (fault == Fault::NONE)
        return {uptimeMs >= MIN_UPTIME_MS ? Verdict::KEEP : Verdict::WAIT, fault};
    return {uptimeMs < DEADLINE_MS ? Verdict::WAIT : Verdict::ROLL_BACK, fault};
}

} // namespace ota_health
