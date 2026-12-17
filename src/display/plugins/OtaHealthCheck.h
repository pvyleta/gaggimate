#pragma once
#include <cstdint>

// Decides whether a display image that boots for the first time after an OTA is kept or rolled back (OtaRollbackPlugin).
// Healthy means the next update can be installed: on the network the display is set up for (the home WiFi when its
// credentials are saved, since updates download through it, otherwise its own access point), the web server started and
// the main loop running. The controller link is left out: it can be down for reasons that have nothing to do with the
// image (controller unpowered, out of BLE range), and an image that passes can always be replaced over WiFi.
namespace ota_health {

// Kept no earlier than this, so an image that crashes during its first minute still goes back.
static constexpr uint32_t MIN_UPTIME_MS = 60000;
// Rolled back if not healthy by then. A normal start, including the 10 s wait for the home WiFi, takes far less.
static constexpr uint32_t DEADLINE_MS = 180000;
// The main loop counts as running if it ran this recently.
static constexpr uint32_t LOOP_STALL_MS = 5000;

struct Health {
    bool homeWifiConfigured = false;
    bool homeWifiConnected = false;
    bool accessPoint = false;
    bool webServerStarted = false;
    bool loopRunning = false;
};

enum class Fault : uint8_t { NONE, NO_HOME_WIFI, NO_ACCESS_POINT, NO_WEB_SERVER, LOOP_STALLED };

inline Fault firstFault(const Health &h) {
    if (h.homeWifiConfigured && !h.homeWifiConnected)
        return Fault::NO_HOME_WIFI;
    if (!h.homeWifiConfigured && !h.accessPoint)
        return Fault::NO_ACCESS_POINT;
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
    case Fault::NO_HOME_WIFI:
        return "not connected to the configured WiFi";
    case Fault::NO_ACCESS_POINT:
        return "access point not running";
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
