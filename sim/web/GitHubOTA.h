// Host shim for GitHubOTA: firmware OTA is unavailable in the simulator.
#pragma once

#include "WString.h"
#include "esp32-hal.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>

class OtaSender;

// Mirrors lib/OTA/src/GitHubOTA.h, which WebUIPlugin.cpp reads.
#ifdef GM_OTA_NO_CONTROLLER_UPDATE
constexpr bool OTA_CONTROLLER_UPDATES_ENABLED = false;
#else
constexpr bool OTA_CONTROLLER_UPDATES_ENABLED = true;
#endif

// The phases WebUIPlugin.cpp names when it refuses an install by tag.
constexpr uint8_t PHASE_DISPLAY_FW = 1;
constexpr uint8_t PHASE_FINISHED = 4;
constexpr uint8_t PHASE_FAILED = 5;

using phase_callback_t = std::function<void(uint8_t phase)>;
using progress_callback_t = std::function<void(uint8_t phase, int progress)>;

struct LatestRelease {
    String url;
    String version;
};

class GitHubOTA {
  public:
    GitHubOTA(const String &display_version, const String &controller_version, const String &release_url,
              phase_callback_t phase_callback = nullptr, progress_callback_t = nullptr, const String & = "firmware.bin",
              const String & = "filesystem.bin", const String & = "controller.bin")
        : _version(display_version), _phase_callback(phase_callback) {}

    void init() {}
    // Like the real class, the latest version is known only once a check has run. The check finds this build's version,
    // or "sim" when the build has none (BUILD_GIT_VERSION is empty in the simulator's CI build).
    // It takes a while, as on Wi-Fi, for a test that the main loop runs on meanwhile.
    LatestRelease findLatestRelease(const String &) {
        delay(2500);
        return {"", _version.isEmpty() ? String("sim") : _version};
    }
    void setLatestRelease(const LatestRelease &release) { _latest = release.version; }
    // `fork/scripts/sim.sh run --ota-offer`: the last check found an update for both boards, so that Update can be tried.
    bool isUpdateAvailable(bool = false) const { return getenv("GAGGIMATE_SIM_OTA_OFFER") != nullptr; }
    String getCurrentVersion() const { return _latest; }
    // Nothing is downloaded or restarted either; the phases show that the update ran and when it ended.
    void update(bool controller = true, bool display = true, OtaSender * = nullptr) {
        printf("sim: would update (controller %d, display %d)\n", controller ? 1 : 0, display ? 1 : 0);
        if (_phase_callback) {
            if (display) {
                _phase_callback(PHASE_DISPLAY_FW);
            }
            _phase_callback(PHASE_FINISHED);
        }
    }
    void setReleaseUrl(const String &) {}
    String getReleaseUrl() const { return ""; }
    void setControllerVersion(const String &) {}
#ifdef GM_OTA_INSTALL_TAG
    // Nothing is downloaded or restarted: it reports the phases, so that the request can be followed over /ws.
    void installDisplay(const String &base_url) {
        printf("sim: would install %s\n", base_url.c_str());
        if (_phase_callback) {
            _phase_callback(PHASE_DISPLAY_FW);
            _phase_callback(PHASE_FINISHED);
        }
    }
#endif

  private:
    String _version;
    String _latest;
    phase_callback_t _phase_callback;
};
