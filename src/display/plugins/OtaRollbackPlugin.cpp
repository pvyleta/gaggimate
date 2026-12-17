#include "OtaRollbackPlugin.h"
#include "../core/Controller.h"
#include "../core/Event.h"
#include "../core/PluginManager.h"
#include <WiFi.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <version.h>

static constexpr char LOG_TAG[] = "OtaRollback";
static constexpr uint32_t CHECK_PERIOD_MS = 1000;

// Arduino's initArduino() marks a pending-verify image valid before setup() unless this returns true.
extern "C" bool verifyRollbackLater() { return true; }

using namespace ota_health;

void OtaRollbackPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    const esp_partition_t *other = esp_ota_get_next_update_partition(nullptr);
    esp_ota_img_states_t otherState;
    if (other != nullptr && esp_ota_get_state_partition(other, &otherState) == ESP_OK) {
        if (otherState == ESP_OTA_IMG_INVALID)
            ESP_LOGW(LOG_TAG, "The update in %s was rolled back: it did not become healthy", other->label);
        else if (otherState == ESP_OTA_IMG_ABORTED)
            ESP_LOGW(LOG_TAG, "The update in %s was rolled back: it restarted before it was confirmed", other->label);
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) != ESP_OK)
        return;
    if (state == ESP_OTA_IMG_NEW) {
        // A bootloader with rollback support moves a new image to pending verify before it boots it.
        ESP_LOGW(LOG_TAG, "%s was installed by OTA, but this bootloader cannot roll updates back", BUILD_GIT_VERSION);
        return;
    }
    if (state != ESP_OTA_IMG_PENDING_VERIFY)
        return; // confirmed already, or flashed over USB
    if (!esp_ota_check_rollback_is_possible()) {
        ESP_LOGW(LOG_TAG, "%s is pending verify, but there is no image to roll back to", BUILD_GIT_VERSION);
        markValid();
        return;
    }

    const Settings &settings = controller->getSettings();
    homeWifiConfigured = settings.getWifiSsid() != "" && settings.getWifiPassword() != "";
    pluginManager->on("webui:server:register", [this](Event const &) { webServerStarted = true; });
    // A healthy image is kept as soon as an update starts, without waiting for MIN_UPTIME_MS: esp_ota_begin() refuses
    // to write while the running image is pending verify, and the restart that ends a controller update would roll the
    // display back. Otherwise the verdict waits for the update to end, so that a rollback cannot cut it off.
    pluginManager->on("ota:update:start", [this](Event const &) {
        const Fault fault = firstFault(sample());
        if (fault == Fault::NONE && !decided.exchange(true)) {
            if (markValid())
                ESP_LOGI(LOG_TAG, "%s is healthy and an update starts, keeping it", BUILD_GIT_VERSION);
            return;
        }
        if (!decided) {
            ESP_LOGW(LOG_TAG, "Update started while %s is pending verify (%s): a display update is refused until it is kept",
                     BUILD_GIT_VERSION, faultText(fault));
            updateRunning = true;
        }
    });
    pluginManager->on("ota:update:end", [this](Event const &) { updateRunning = false; });
    if (xTaskCreatePinnedToCore(checkTask, "OtaRollback", 4096, this, 1, nullptr, 1) != pdPASS) {
        ESP_LOGE(LOG_TAG, "Could not start the health check, keeping %s", BUILD_GIT_VERSION);
        markValid();
        return;
    }
    ESP_LOGI(LOG_TAG, "%s is pending verify: kept once healthy after %us, rolled back if not healthy by %us", BUILD_GIT_VERSION,
             static_cast<unsigned>(MIN_UPTIME_MS / 1000), static_cast<unsigned>(DEADLINE_MS / 1000));
}

void OtaRollbackPlugin::loop() { lastLoop = millis(); }

void OtaRollbackPlugin::checkTask(void *arg) {
    static_cast<OtaRollbackPlugin *>(arg)->runCheck();
    vTaskDelete(nullptr);
}

void OtaRollbackPlugin::runCheck() {
    while (!decided) {
        vTaskDelay(pdMS_TO_TICKS(CHECK_PERIOD_MS));
        const uint32_t now = millis();
        const Decision decision = decide(now, sample());
        if (decision.verdict == Verdict::WAIT || updateRunning || decided.exchange(true))
            continue;
        if (decision.verdict == Verdict::KEEP) {
            if (markValid())
                ESP_LOGI(LOG_TAG, "%s is healthy after %us, keeping it", BUILD_GIT_VERSION, static_cast<unsigned>(now / 1000));
            return;
        }
        ESP_LOGE(LOG_TAG, "%s is not healthy after %us (%s), rolling back", BUILD_GIT_VERSION, static_cast<unsigned>(now / 1000),
                 faultText(decision.fault));
        delay(100); // let the log line out before the restart
        const esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
        // Still pending verify: keep the image rather than leave it so, as esp_ota_begin() refuses every update until it is
        // marked valid.
        ESP_LOGE(LOG_TAG, "Rollback failed: %s", esp_err_to_name(err));
        markValid();
        return;
    }
}

Health OtaRollbackPlugin::sample() const {
    Health health;
    health.homeWifiConfigured = homeWifiConfigured;
    health.homeWifiConnected = WiFi.status() == WL_CONNECTED;
    const wifi_mode_t mode = WiFi.getMode();
    health.accessPoint = mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA;
    health.webServerStarted = webServerStarted;
    const uint32_t loopAt = lastLoop;
    health.loopRunning = loopAt != 0 && millis() - loopAt < LOOP_STALL_MS;
    return health;
}

bool OtaRollbackPlugin::markValid() {
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err != ESP_OK) {
        ESP_LOGE(LOG_TAG, "Could not mark %s valid (%s): it is rolled back at the next restart", BUILD_GIT_VERSION,
                 esp_err_to_name(err));
        return false;
    }
    return true;
}
