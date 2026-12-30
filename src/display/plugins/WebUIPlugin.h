#ifndef WEBUIPLUGIN_H
#define WEBUIPLUGIN_H

#define ELEGANTOTA_USE_ASYNC_WEBSERVER 1

#include <DNSServer.h>
#include <atomic>
#include <memory>
#include <mutex>

#include "GitHubOTA.h"
#ifdef GM_OTA_INSTALL_TAG
#include "OtaTag.h"
#include <UpdateClaim.h>
#endif
#ifdef GM_OTA_START_GATE
#include <display/core/OtaStartGate.h>
#endif
#ifdef GM_OTA_CHECK_RETRY
#include <UpdateCheckSchedule.h>
#endif
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <display/core/Plugin.h>
#include <display/plugins/WebSocketHandler.h>
#include <display/util/PsramAllocator.h>

constexpr size_t UPDATE_CHECK_INTERVAL = 30 * 60 * 1000;
constexpr uint32_t UPDATE_CHECK_STACK_SIZE = 8192;
constexpr size_t DNS_PERIOD = 50;
constexpr unsigned long RESTART_DELAY = 2000; // long enough to send a lost packet of the reply again

const String LOCAL_URL = "http://4.4.4.1/";
// The fork's envs override these with build flags (GM_OTA_RELEASE_URL, GM_OTA_DISPLAY_FIRMWARE,
// GM_OTA_DISPLAY_FILESYSTEM); without them the values are upstream's, so the stock envs are unchanged.
// GM_OTA_RELEASE_URL ends in a slash. GM_OTA_NO_CONTROLLER_UPDATE (see GitHubOTA.h) turns off controller updates.
#ifndef GM_OTA_RELEASE_URL
#define GM_OTA_RELEASE_URL "https://github.com/jniebuhr/gaggimate/releases/"
#endif
const String RELEASE_URL = GM_OTA_RELEASE_URL;
// Headless builds must pull their own release assets; the screen firmware would not boot on them.
#ifdef GAGGIMATE_HEADLESS
#ifndef GM_OTA_DISPLAY_FIRMWARE
#define GM_OTA_DISPLAY_FIRMWARE "display-headless-firmware.bin"
#endif
#ifndef GM_OTA_DISPLAY_FILESYSTEM
#define GM_OTA_DISPLAY_FILESYSTEM "display-headless-filesystem.bin"
#endif
#else
#ifndef GM_OTA_DISPLAY_FIRMWARE
#define GM_OTA_DISPLAY_FIRMWARE "display-firmware.bin"
#endif
#ifndef GM_OTA_DISPLAY_FILESYSTEM
#define GM_OTA_DISPLAY_FILESYSTEM "display-filesystem.bin"
#endif
#endif
constexpr char OTA_DISPLAY_FIRMWARE[] = GM_OTA_DISPLAY_FIRMWARE;
constexpr char OTA_DISPLAY_FILESYSTEM[] = GM_OTA_DISPLAY_FILESYSTEM;

class ProfileManager;
class MachineProfileStore;

class WebUIPlugin : public Plugin {
  public:
    WebUIPlugin();
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    void setupServer();
    void start();
    void stop();

    // OTA requests arrive over the WebSocket but are executed here, where GitHubOTA lives
    void handleOTASettings(JsonDocument &request);
    void handleOTAStart(JsonDocument &request);
#ifdef GM_OTA_INSTALL_TAG
    // A start request that names a release tag, run from loop()
    void installRequestedTag();
    void refuseTag(const String &tag, const String &rid, const char *reason);
    bool tagInstallAllowed() const;
    String updateTag;
    String updateRid; // the request's id, which a refusal carries back
    // Set after updateTag, as the request arrives on the AsyncTCP task, and cleared only when the install has ended: while
    // it is set, no other update request is taken.
    std::atomic<bool> tagRequested{false};
#endif
#ifdef GM_OTA_START_GATE
    // An update from req:ota-start starts only when one is offered and no process or autotune runs, and puts the machine
    // in Standby first
    bool startUpdate(const String &component, const String &rid);
    bool takeUpdate(const String &component);
    void releaseUpdate();
    void refuseUpdate(const String &component, const String &rid, const char *reason);
#endif

    // HTTP handlers
    // Serves the web UI from the firmware-embedded, memory-mapped flash blob
    // (catch-all for any path not claimed by an explicit route). [GM-106]
    void serveWebAsset(AsyncWebServerRequest *request);
    void handleMachineProfiles(AsyncWebServerRequest *request);
    void handleSettings(AsyncWebServerRequest *request);
    void handleBLEScaleList(AsyncWebServerRequest *request);
    void handleBLEScaleScan(AsyncWebServerRequest *request);
    void handleBLEScaleConnect(AsyncWebServerRequest *request);
    void handleBLEScaleInfo(AsyncWebServerRequest *request);
    void handleBLEScaleForget(AsyncWebServerRequest *request);
    // The update check waits for GitHub for seconds, so a short task does it. loop() starts it and takes its result.
    enum class CheckState : uint8_t { Idle, Running, Done };
    void startUpdateCheck();
    void findLatestRelease();
    void finishUpdateCheck();
    std::atomic<CheckState> checkState{CheckState::Idle};
    std::atomic<bool> checkRequested{false}; // the channel changed: check at once
    String checkUrl;
    LatestRelease foundRelease;

    void updateOTAStatus(const String &version);
    void sendOTAStatus();
    void updateOTAProgress(uint8_t phase, int progress);

    // How full the storage is. LittleFS counts its blocks by walking the whole file system, so a short task does it. The status
    // goes out with the last figures, and again when the task found new ones.
    struct StorageFigures {
        size_t flashTotal = 0; // 0: not read yet
        size_t flashUsed = 0;
        uint64_t sdTotal = 0;
        uint64_t sdUsed = 0;
    };
    void refreshStorage();
    void readStorage();
    std::mutex storageMutex; // guards `storage`
    StorageFigures storage;
    std::atomic<bool> storageReading{false};
    std::atomic<bool> storageChanged{false};

    // Core dump download
    void handleCoreDumpDownload(AsyncWebServerRequest *request);

    // Profile images on the SD card (pre-converted 300x300 RGB565 from the web UI)
    void handleProfileImage(AsyncWebServerRequest *request);
    void handleProfileImageBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total);

    GitHubOTA *ota = nullptr;
    AsyncWebServer server;
    WebSocketHandler wsHandler;
    Controller *controller = nullptr;
    PluginManager *pluginManager = nullptr;
    std::unique_ptr<DNSServer> dnsServer;
    ProfileManager *profileManager = nullptr;
    MachineProfileStore *machineProfiles = nullptr;

    long lastUpdateCheck = 0;
#ifdef GM_OTA_CHECK_RETRY
    // Replaces lastUpdateCheck: the first check soon after the network is up, and a failed one retried sooner (#294).
    gm_update_check::Schedule updateCheck;
#endif
    long lastDns = 0;
    // Set on the AsyncTCP task by a settings save that asks for a restart; loop() restarts RESTART_DELAY after it.
    std::atomic<unsigned long> restartRequestedAt{0};
    std::atomic<bool> restartRequested{false};
    bool updating = false;
    bool apMode = false;
    bool serverRunning = false;
    bool pluginHooksRegistered = false;
    String updateComponent = "";

    // One upload at a time; a new upload takes over a stale one whose client went away.
    AsyncWebServerRequest *imageUploadRequest = nullptr;
    File imageUploadFile;
    String imageUploadError;
};

#endif // WEBUIPLUGIN_H
