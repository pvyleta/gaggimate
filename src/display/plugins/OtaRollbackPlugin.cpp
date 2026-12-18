#include "OtaRollbackPlugin.h"
#include "../core/Event.h"
#include "../core/PluginManager.h"
#include <Arduino.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <version.h>

static constexpr char LOG_TAG[] = "OtaRollback";
static constexpr uint32_t CHECK_PERIOD_MS = 1000;

// Arduino's initArduino() marks a pending-verify image valid before setup() unless this returns true.
extern "C" bool verifyRollbackLater() { return true; }

using namespace ota_health;

OtaRollbackPlugin *OtaRollbackPlugin::instance = nullptr;

void OtaRollbackPlugin::setup(Controller *, PluginManager *pluginManager) {
    // The other slot keeps this state until the next update overwrites it, so this reports an older update too.
    const esp_partition_t *other = esp_ota_get_next_update_partition(nullptr);
    esp_ota_img_states_t otherState;
    if (other != nullptr && esp_ota_get_state_partition(other, &otherState) == ESP_OK) {
        const char *reason = otherState == ESP_OTA_IMG_INVALID   ? "unhealthy"
                             : otherState == ESP_OTA_IMG_ABORTED ? "restarted"
                                                                 : nullptr;
        if (reason != nullptr) {
            ESP_LOGW(LOG_TAG, "An update in %s was rolled back (%s)", other->label, reason);
            // WebUIPlugin, set up before this plugin, adds it to res:ota-settings and with that to the support data.
            pluginManager->trigger("ota:update:rolledback", "reason", String(reason));
        }
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) != ESP_OK)
        return;
    if (state == ESP_OTA_IMG_NEW) {
        // A bootloader with rollback support moves a new image to pending verify before it boots it.
        ESP_LOGI(LOG_TAG, "%s was installed by OTA, but this bootloader cannot roll updates back", BUILD_GIT_VERSION);
        return;
    }
    if (state != ESP_OTA_IMG_PENDING_VERIFY)
        return; // confirmed already, or flashed over USB
    if (!esp_ota_check_rollback_is_possible()) {
        ESP_LOGW(LOG_TAG, "%s is pending verify, but there is no image to roll back to", BUILD_GIT_VERSION);
        markValid();
        return;
    }

    pluginManager->on("webui:server:register", [this](Event const &) { webServerStarted = true; });
    // esp_ota_begin() refuses to write while the running image is pending verify, and the restart that ends a controller
    // update would roll the display back. An update is started through the web server from the main loop, so the image
    // is healthy at this point and is kept without waiting for MIN_UPTIME_MS.
    pluginManager->on("ota:update:start", [this](Event const &) { keep("an update starts"); });
    instance = this;
    if (esp_register_shutdown_handler(onRestart) != ESP_OK)
        ESP_LOGW(LOG_TAG, "No shutdown handler: a restart before %us rolls %s back", static_cast<unsigned>(MIN_UPTIME_MS / 1000),
                 BUILD_GIT_VERSION);
    if (xTaskCreatePinnedToCore(checkTask, "OtaRollback", 4096, this, 1, nullptr, 1) != pdPASS) {
        ESP_LOGE(LOG_TAG, "Could not start the health check, keeping %s", BUILD_GIT_VERSION);
        decided = true;
        markValid();
        return;
    }
    ESP_LOGI(LOG_TAG, "%s is pending verify: kept once healthy after %us, rolled back if not healthy by %us", BUILD_GIT_VERSION,
             static_cast<unsigned>(MIN_UPTIME_MS / 1000), static_cast<unsigned>(DEADLINE_MS / 1000));
}

void OtaRollbackPlugin::loop() { lastLoop = millis(); }

// Runs for esp_restart() only. A panic, watchdog or brownout reset skips the shutdown handlers, so a crashing image still
// goes back, and so does one that restarts before its web server is up, such as after a failed panel init.
void OtaRollbackPlugin::onRestart() {
    if (instance != nullptr && firstFault(instance->sample()) == Fault::NONE)
        instance->keep("it restarts");
}

void OtaRollbackPlugin::checkTask(void *arg) {
    static_cast<OtaRollbackPlugin *>(arg)->runCheck();
    vTaskDelete(nullptr);
}

void OtaRollbackPlugin::runCheck() {
    while (!decided) {
        vTaskDelay(pdMS_TO_TICKS(CHECK_PERIOD_MS));
        const uint32_t now = millis();
        const Decision decision = decide(now, sample());
        if (decision.verdict == Verdict::KEEP) {
            keep("it is healthy");
            return;
        }
        if (decision.verdict == Verdict::WAIT || decided.exchange(true))
            continue;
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
    health.webServerStarted = webServerStarted;
    const uint32_t loopAt = lastLoop;
    health.loopRunning = loopAt != 0 && millis() - loopAt < LOOP_STALL_MS;
    return health;
}

void OtaRollbackPlugin::keep(const char *why) {
    if (decided.exchange(true))
        return;
    if (markValid())
        ESP_LOGI(LOG_TAG, "Keeping %s: %s after %us", BUILD_GIT_VERSION, why, static_cast<unsigned>(millis() / 1000));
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
