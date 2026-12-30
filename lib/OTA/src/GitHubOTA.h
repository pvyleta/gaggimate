#ifndef ESP_GITHUB_OTA_H
#define ESP_GITHUB_OTA_H

#include "ControllerOTA.h"
#include <WiFiClientSecure.h>

#include "semver.h"

constexpr uint8_t PHASE_IDLE = 0;
constexpr uint8_t PHASE_DISPLAY_FW = 1;
constexpr uint8_t PHASE_DISPLAY_FS = 2;
constexpr uint8_t PHASE_CONTROLLER_FW = 3;
constexpr uint8_t PHASE_FINISHED = 4;
constexpr uint8_t PHASE_FAILED = 5;

// Build flag GM_OTA_NO_CONTROLLER_UPDATE: upstream's controller update (an ESP32 image) does not fit a BlackPill, whose
// controller comes with the module (releasing.md 2.4): none is offered, reported as available or attempted.
#ifdef GM_OTA_NO_CONTROLLER_UPDATE
constexpr bool OTA_CONTROLLER_UPDATES_ENABLED = false;
#else
constexpr bool OTA_CONTROLLER_UPDATES_ENABLED = true;
#endif

using phase_callback_t = std::function<void(uint8_t phase)>;
using progress_callback_t = std::function<void(uint8_t phase, int progress)>;

// What an update check found; the version is empty if it found none.
struct LatestRelease {
    String url;
    String version;
};

class GitHubOTA {
  public:
    GitHubOTA(const String &display_version, const String &controller_version, const String &release_url,
              const phase_callback_t &phase_callback, const progress_callback_t &progress_callback,
              const String &firmware_name = "firmware.bin", const String &filesystem_name = "filesystem.bin",
              const String &controller_firmware_name = "controller.bin");

    void init();
    // The update check in two halves. findLatestRelease() waits for the network, for seconds, and touches nothing the other
    // methods use, so it may run in a task of its own, one at a time. setLatestRelease() takes its result.
    LatestRelease findLatestRelease(String release_url);
    void setLatestRelease(const LatestRelease &release);
    bool isUpdateAvailable(bool controller = false) const;
    String getCurrentVersion() const;
    void update(bool controller = true, bool display = true, OtaSender *controllerLink = nullptr);
    void setReleaseUrl(const String &release_url);
    String getReleaseUrl() const;
    void setControllerVersion(const String &controller_version);
#ifdef GM_OTA_INSTALL_TAG
    // Fork: installs the module image of one named release, whatever its version, and restarts. base_url ends in a slash.
    void installDisplay(const String &base_url);
#endif

  private:
    bool displayUpdateOffered() const;
    bool flashDisplayFirmware(const String &url);
    void setPhase(uint8_t newPhase);

    uint8_t phase = PHASE_IDLE;
    semver_t _version;
    semver_t _controller_version;
    String _latest_version_string;
    semver_t _latest_version = {0, 0, 0, nullptr, nullptr};
    String _release_url;
    String _latest_url;
    String _firmware_name;
    String _filesystem_name;
    String _controller_firmware_name;
    WiFiClientSecure _wifi_client;
    ControllerOTA _controller_ota;
    phase_callback_t _phase_callback = nullptr;
    progress_callback_t _progress_callback = nullptr;
    bool _controller_update_required = false;
    bool _screen_update_required = false;
};

#endif
