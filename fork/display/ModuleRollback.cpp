#include "ModuleRollback.h"

#ifdef GM_MODULE_ROLLBACK

#include <WiFi.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <display/core/Controller.h>
#include <display/core/Event.h>
#include <display/core/PluginManager.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <version.h>
#ifdef GM_REMOTE_LOG
#include <ControllerLog.h>
#endif

using namespace gm::trial;

namespace {
constexpr bool sameState(esp_ota_img_states_t idf, gm::ModuleImageState ours) {
    return static_cast<uint32_t>(idf) == static_cast<uint32_t>(ours);
}
} // namespace
static_assert(sameState(ESP_OTA_IMG_NEW, gm::MODULE_IMAGE_NEW) &&
                  sameState(ESP_OTA_IMG_PENDING_VERIFY, gm::MODULE_IMAGE_PENDING_VERIFY) &&
                  sameState(ESP_OTA_IMG_VALID, gm::MODULE_IMAGE_VALID) &&
                  sameState(ESP_OTA_IMG_INVALID, gm::MODULE_IMAGE_INVALID) &&
                  sameState(ESP_OTA_IMG_ABORTED, gm::MODULE_IMAGE_ABORTED) &&
                  sameState(ESP_OTA_IMG_UNDEFINED, gm::MODULE_IMAGE_UNDEFINED),
              "esp_ota_img_states_t changed: update ModuleTrial.h");

// Arduino's start-up (initArduino() in the core's esp32-hal-misc.c) marks an image on trial valid unless this returns true.
// ModuleRollback's check decides instead.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

constexpr const char *LOG_TAG = "ModuleRollback";
// The record of the last trial, across the module's restarts: its version, its ELF SHA-256 prefix, the outcome and the fault.
constexpr const char *PREFS_NAMESPACE = "gm_trial";
constexpr const char *KEY_VERSION = "ver";
constexpr const char *KEY_SHA = "sha";
constexpr const char *KEY_OUTCOME = "end";
constexpr const char *KEY_FAULT = "why";
constexpr size_t SHA_BYTES = 8; // enough to tell builds apart
constexpr size_t SHA_CHARS = 2 * SHA_BYTES + 1;
constexpr size_t VERSION_CHARS = 48;

unsigned long seconds(uint32_t ms) { return static_cast<unsigned long>(ms / 1000); }

} // namespace

ModuleRollback &ModuleRollback::instance() {
    static ModuleRollback rollback;
    return rollback;
}

void ModuleRollback::setup(Controller *controller, PluginManager *plugins) {
    _recordOpen = _record.begin(PREFS_NAMESPACE, false);
    if (!_recordOpen)
        ESP_LOGW(LOG_TAG, "Could not open the preferences: the outcome of a trial is not kept");
    reportOtherSlot(); // before this start's own trial overwrites the record

    const Settings &settings = controller->getSettings();
    _homeWifiSet = settings.getWifiSsid() != "" && settings.getWifiPassword() != "";    // as Controller::setupWifi()
    plugins->on("webui:server:register", [this](Event const &) { _webServer = true; }); // right before server.begin()
    plugins->on("ota:update:start", [this](Event const &) { _updating = true; });
    plugins->on("ota:update:end", [this](Event const &) { _updating = false; });
    // The controller log takes lines once it is attached to the wired link, at this event (ControllerLog.cpp).
    plugins->on("controller:link:setup", [this](Event const &) {
#ifdef GM_REMOTE_LOG
        if (_otherLine[0] != '\0')
            ControllerLog::instance().note("module image: %s", _otherLine);
        if (_startLine[0] != '\0')
            ControllerLog::instance().note("module image: %s", _startLine);
#endif
    });

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    const esp_err_t stateErr = running != nullptr ? esp_ota_get_state_partition(running, &state) : ESP_ERR_NOT_FOUND;
    const Start start = classifyStart(stateErr == ESP_OK, static_cast<uint32_t>(state),
                                      stateErr == ESP_OK && esp_ota_check_rollback_is_possible());
    switch (start) {
    case Start::NotOnTrial:
        snprintf(_startLine, sizeof(_startLine), "%s runs, kept (not on trial)", BUILD_GIT_VERSION);
        break;
    case Start::NoRollback:
        snprintf(_startLine, sizeof(_startLine),
                 "%s was not started on trial (state new): this module's bootloader does not roll images back",
                 BUILD_GIT_VERSION);
        break;
    case Start::Unknown:
        snprintf(_startLine, sizeof(_startLine), "%s: no trial, its state is not known (%s, %lu)", BUILD_GIT_VERSION,
                 esp_err_to_name(stateErr), static_cast<unsigned long>(state));
        break;
    case Start::NoFallback:
        snprintf(_startLine, sizeof(_startLine), "%s runs on trial, but no other image could boot instead: %s", BUILD_GIT_VERSION,
                 keep() ? "kept" : "not marked valid");
        break;
    case Start::OnTrial:
        if (_recordOpen) {
            char sha[SHA_CHARS] = "";
            const esp_app_desc_t *self = esp_ota_get_app_description();
            elfShaPrefix(sha, sizeof(sha), self->app_elf_sha256, SHA_BYTES);
            _record.putString(KEY_VERSION, BUILD_GIT_VERSION);
            _record.putString(KEY_SHA, sha);
            _record.putUChar(KEY_OUTCOME, static_cast<uint8_t>(Outcome::OnTrial));
            _record.putUChar(KEY_FAULT, static_cast<uint8_t>(Fault::None));
        }
        if (xTaskCreatePinnedToCore(taskFn, "ModTrial", 4096, this, 1, nullptr, 1) != pdPASS) {
            snprintf(_startLine, sizeof(_startLine), "%s runs on trial, but its check could not start: %s", BUILD_GIT_VERSION,
                     keep() ? "kept" : "not marked valid");
            break;
        }
        snprintf(_startLine, sizeof(_startLine),
                 "%s runs on trial: kept once healthy after %lu s, back to slot %s if not healthy by %lu s", BUILD_GIT_VERSION,
                 seconds(MIN_UPTIME_MS), _slot, seconds(DEADLINE_MS));
        break;
    }
    if (_startLine[0] != '\0')
        ESP_LOGI(LOG_TAG, "%s", _startLine);
}

void ModuleRollback::loop() { _loopMs = millis(); }

void ModuleRollback::taskFn(void *arg) {
    static_cast<ModuleRollback *>(arg)->run();
    vTaskDelete(nullptr);
}

void ModuleRollback::run() {
    bool toldWaiting = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(PERIOD_MS));
        const uint32_t now = millis();
        const Health health = sample();
        const Decision decision = decide(now, health);
        if (decision.verdict == Verdict::Keep) {
            if (keep())
                note("%s kept: healthy after %lu s", BUILD_GIT_VERSION, seconds(now));
            return;
        }
        if (decision.verdict == Verdict::RollBack) {
            saveOutcome(Outcome::RolledBack, decision.fault);
            note("%s after %lu s: rolling back to slot %s", faultText(decision.fault), seconds(now), _slot);
            vTaskDelay(pdMS_TO_TICKS(100)); // lets the line reach the serial port before the restart
            // Returns only if it failed, with the image still pending verify: keep it rather than leave it so, which would
            // refuse every update (esp_ota_begin()) and go back at whatever restart comes next.
            const esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
            note("the rollback failed (%s): %s", esp_err_to_name(err), keep() ? "kept" : "not marked valid");
            return;
        }
        if (!toldWaiting && now >= MIN_UPTIME_MS) {
            toldWaiting = true;
            note("not kept yet after %lu s: %s%s", seconds(now), faultText(decision.fault),
                 health.updateRunning ? "; an update runs" : "");
        }
    }
}

Health ModuleRollback::sample() const {
    Health health;
#ifdef GM_MODULE_TRIAL_NEVER_HEALTHY
    health.benchBuild = true;
#endif
    health.homeWifiSet = _homeWifiSet;
    health.homeWifiJoined = WiFi.status() == WL_CONNECTED;
    const wifi_mode_t mode = WiFi.getMode();
    health.accessPoint = mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA;
    health.webServer = _webServer.load();
    const uint32_t lastLoop = _loopMs.load();
    health.loopRunning = lastLoop != 0 && millis() - lastLoop < LOOP_STALL_MS;
    health.updateRunning = _updating.load();
    return health;
}

// The other slot holds the image that ran before, or the one that went back. Only the second is reported.
void ModuleRollback::reportOtherSlot() {
    const esp_partition_t *other = esp_ota_get_next_update_partition(nullptr);
    if (other == nullptr)
        return;
    snprintf(_slot, sizeof(_slot), "%s", other->label);
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(other, &state) != ESP_OK || !rolledBack(static_cast<uint32_t>(state)))
        return;
    bool matches = false;
    char version[VERSION_CHARS] = "";
    Outcome outcome = Outcome::OnTrial;
    Fault fault = Fault::None;
    esp_app_desc_t desc;
    char sha[SHA_CHARS];
    if (_recordOpen && _record.isKey(KEY_SHA) && esp_ota_get_partition_description(other, &desc) == ESP_OK &&
        elfShaPrefix(sha, sizeof(sha), desc.app_elf_sha256, SHA_BYTES)) {
        char kept[SHA_CHARS] = "";
        _record.getString(KEY_SHA, kept, sizeof(kept));
        matches = strcmp(kept, sha) == 0;
        if (matches) {
            _record.getString(KEY_VERSION, version, sizeof(version));
            outcome = static_cast<Outcome>(_record.getUChar(KEY_OUTCOME, static_cast<uint8_t>(Outcome::OnTrial)));
            fault = static_cast<Fault>(_record.getUChar(KEY_FAULT, static_cast<uint8_t>(Fault::None)));
        }
    }
    if (formatRolledBack(_otherLine, sizeof(_otherLine), _slot, matches, version, outcome, fault) > 0)
        ESP_LOGW(LOG_TAG, "%s", _otherLine);
}

bool ModuleRollback::keep() {
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err != ESP_OK) {
        note("%s could not be marked valid (%s): it goes back at the next restart", BUILD_GIT_VERSION, esp_err_to_name(err));
        return false;
    }
    saveOutcome(Outcome::Kept, Fault::None);
    return true;
}

void ModuleRollback::saveOutcome(Outcome outcome, Fault fault) {
    if (!_recordOpen)
        return;
    _record.putUChar(KEY_OUTCOME, static_cast<uint8_t>(outcome));
    _record.putUChar(KEY_FAULT, static_cast<uint8_t>(fault));
}

void ModuleRollback::note(const char *fmt, ...) {
    char line[LINE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    ESP_LOGI(LOG_TAG, "%s", line);
#ifdef GM_REMOTE_LOG
    ControllerLog::instance().note("module image: %s", line);
#endif
}

#endif // GM_MODULE_ROLLBACK
