#include "Controller.h"
#include "ArduinoJson.h"
#include "esp_coexist.h"
#include "esp_sntp.h"
#include <LittleFS.h>
#include <SD_MMC.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <display/config.h>
#include <display/core/constants.h>
#include <display/util/ChannelNoise.h>
#include <esp_wifi.h>
#ifdef GM_REMOTE_LOG
#include <ControllerLog.h> // fork/display
#endif
#ifdef GM_DISPLAY_LOG
#include <DisplayLog.h>
#endif
#ifdef GM_CONTROLLER_SLOTS
#include <ControllerSlots.h>
#endif
#ifdef GM_MODULE_ROLLBACK
#include <ModuleRollback.h>
#endif
#ifdef GM_SCALED_TEMP_OFFSET
#include <ScaledTempOffset.h>
#endif
#ifdef GM_PROFILE_BOILER_STEP
#include <ProfileBoilerStep.h>
#endif
#ifdef GM_DRINKS
#include <DrinksGrind.h>
#include <DrinksPlugin.h>
#endif
#ifdef GM_GROUP_WARMUP
#include <GroupWarmup.h>
#endif
#ifdef GM_BREW_GUARD
#include <BrewGuard.h>
#endif
#ifdef GM_PUMP_DUTY
#include <PumpDuty.h>
#endif
#ifdef GM_TOOL_RUN_CLEANUP
#include <ToolRunCleanupPlugin.h>
#endif
#ifdef GM_REMOTE_SCREEN
#include <RemoteScreen.h>
#endif
#include <display/core/process/BrewProcess.h>
#include <display/core/process/GrindProcess.h>
#include <display/core/process/PumpProcess.h>
#include <display/core/process/SteamProcess.h>
#include <display/core/static_profiles.h>
#include <display/core/zones.h>
#include <display/plugins/AutoWakeupPlugin.h>
#include <display/plugins/BoilerFillPlugin.h>
#include <display/plugins/CleaningSchedulePlugin.h>
#include <display/plugins/LedControlPlugin.h>
#include <display/plugins/SetupWizardPlugin.h>
#include <display/plugins/ShotHistoryPlugin.h>
#include <display/plugins/SmartDosePlugin.h>
#include <display/plugins/SmartGrindPlugin.h>
#include <display/plugins/WebUIPlugin.h>
#include <display/plugins/mahlkonig/MahlkonigPlugin.h>
#include <display/util/ApSsid.h>
#include <display/util/FsUtil.h>
#ifndef GAGGIMATE_SIM // network/BLE plugins are device-only
#include <display/plugins/BLEScalePlugin.h>
#include <display/plugins/HomekitPlugin.h>
#include <display/plugins/ImprovPlugin.h>
#include <display/plugins/MQTTPlugin.h>
#include <display/plugins/NetworkWatchdogPlugin.h>
#include <display/plugins/WifiStaWatchdogPlugin.h>
#include <display/plugins/mDNSPlugin.h>
#endif
#include <display/util/PsramAllocator.h>
#if defined(GAGGIMATE_HEADLESS)
#include <display/drivers/HeadlessDriver.h>
#elif defined(GAGGIMATE_SIM)
#include <SdlDriver.h> // desktop SDL panel stands in for the hardware drivers
#ifdef GM_SIM_WIDE_PANEL
#include <WideDriver.h> // fork/wide
#endif
#elif defined(GM_WIDE_DISPLAY) // the fork's wide display (ADR 47)
#include <WideDriver.h>
#else
#include <Preferences.h>
#include <display/drivers/AmoledDisplayDriver.h>
#include <display/drivers/LilyGoDriver.h>
#include <display/drivers/WaveshareDriver.h>
#endif

const String LOG_TAG = F("Controller");
constexpr uint32_t ADDON_HW_SCALE = 8;
constexpr double DISPLAY_NEGATIVE_WEIGHT_THRESHOLD = -0.1;

float normalizeWeightForDisplay(double measurement) {
    return measurement <= 0.0 && measurement > DISPLAY_NEGATIVE_WEIGHT_THRESHOLD ? 0.0f : static_cast<float>(measurement);
}

void Controller::setup() {
    mode = MODE_STANDBY;

    // Web assets are served from this partition. LittleFS (not SPIFFS): SPIFFS
    // has no directory tree, so stat()/exists() is O(whole filesystem) and a
    // miss scans every page -- the web handler does that synchronously in the
    // async_tcp task for every request, which under a multi-tab load burst
    // pegged CPU0 for >5s and tripped the task watchdog (reboot). LittleFS
    // lookups are O(path). maxOpenFiles 16 for concurrent asset serving. [GM-90]
    if (!LittleFS.begin(true, "/littlefs", 16)) {
        Serial.println(F("An Error has occurred while mounting LittleFS"));
    }
#ifdef GM_DISPLAY_LOG // the fork's: the display's own log, kept in RAM and flash (#615)
    DisplayLog::instance().begin();
#endif

    setupPanel();

    pluginManager = new PluginManager();
    warnings.setup(this);
#ifndef GAGGIMATE_HEADLESS
    ui = new DefaultUI(this, driver, pluginManager);
#endif
    if (driver->supportsSDCard() && driver->installSDCard()) {
        sdcard = true;
        ESP_LOGI(LOG_TAG, "SD Card detected and mounted");
        ESP_LOGI(LOG_TAG, "Used: %lluMB, Capacity: %lluMB", SD_MMC.usedBytes() / 1024 / 1024, SD_MMC.cardSize() / 1024 / 1024);
        seedSDCard();
    }
    FS *fs = &LittleFS;
    if (sdcard) {
        fs = &SD_MMC;
    }
    profileManager = new ProfileManager(fs, "/p", settings, pluginManager);
    profileManager->setup();
#ifdef GM_DRINKS // the fork's drinks (#381), next to the profiles they point at
    drinkStore = new DrinkStore(fs, "/drinks.json", profileManager);
    drinkStore->setup();
#endif
#ifndef GAGGIMATE_SIM // mDNS/HomeKit are device-only
    if (settings.isHomekit())
        pluginManager->registerPlugin(new HomekitPlugin(settings.getWifiSsid(), settings.getWifiPassword()));
    else
        pluginManager->registerPlugin(new mDNSPlugin());
#endif
    if (settings.isBoilerFillActive()) {
        pluginManager->registerPlugin(new BoilerFillPlugin());
    }
    if (settings.isSmartGrindActive()) {
        pluginManager->registerPlugin(new SmartGrindPlugin());
    }
#ifndef GAGGIMATE_SIM // MQTT/HomeAssistant is device-only
    if (settings.isHomeAssistant()) {
        pluginManager->registerPlugin(new MQTTPlugin());
    }
#endif
#ifdef GM_REMOTE_LOG // the fork's: before WebUIPlugin, whose server it adds routes to
    pluginManager->registerPlugin(&ControllerLog::instance());
#endif
#ifdef GM_DISPLAY_LOG // the fork's: before WebUIPlugin, for the same reason
    pluginManager->registerPlugin(&DisplayLog::instance());
#endif
    pluginManager->registerPlugin(new WebUIPlugin());
    if (settings.isMahlkonigActive()) {
        pluginManager->registerPlugin(new MahlkonigPlugin());
    }
#ifndef GAGGIMATE_SIM // WiFi watchdogs and BLE scales are device-only
    pluginManager->registerPlugin(new NetworkWatchdogPlugin());
    pluginManager->registerPlugin(new WifiStaWatchdogPlugin());
    pluginManager->registerPlugin(new ImprovPlugin());
#endif
    pluginManager->registerPlugin(&ShotHistory);
#ifndef GAGGIMATE_SIM
    pluginManager->registerPlugin(&BLEScales);
#endif
    if (settings.isSmartDoseActive()) {
        pluginManager->registerPlugin(&SmartDose);
    }
    pluginManager->registerPlugin(new LedControlPlugin());
    pluginManager->registerPlugin(new AutoWakeupPlugin());
    pluginManager->registerPlugin(new CleaningSchedulePlugin());
    pluginManager->registerPlugin(new SetupWizardPlugin());
#ifdef GM_CONTROLLER_SLOTS // the fork's: the controller update at start
    pluginManager->registerPlugin(&ControllerSlots::instance());
#endif
#ifdef GM_MODULE_ROLLBACK // the fork's: a new module image is kept only once it runs healthy
    pluginManager->registerPlugin(&ModuleRollback::instance());
#endif
#ifdef GM_TOOL_RUN_CLEANUP // the fork's: puts the machine back after a pump tool whose page is gone (#513)
    pluginManager->registerPlugin(new ToolRunCleanupPlugin());
#endif
#ifdef GM_REMOTE_SCREEN // the fork's: the screen read over the web server (fork/display/RemoteScreen.h)
    pluginManager->on("webui:server:setup",
                      [](Event const &event) { remote_screen::routes(*event.getPointer<AsyncWebServer>("server")); });
#endif
#ifdef GM_DRINKS // the fork's: what a drink does around its shot (#386)
    pluginManager->registerPlugin(&DrinksPlugin::instance());
#endif
    pluginManager->setup(this);

    pluginManager->on("profiles:profile:save", [this](Event const &event) {
        String id = event.getString("id");
        if (id == profileManager->getSelectedProfile().id) {
            this->handleProfileUpdate();
        }
    });

    pluginManager->on("profiles:profile:select", [this](Event const &event) { this->handleProfileUpdate(); });

    buttons.setCallback([this](uint8_t index, ButtonHandler::Event event) { onButtonEvent(index, event); });

#ifndef GAGGIMATE_HEADLESS
    ui->init();
#endif
    this->onScreenReady();

    updateLastAction();
    xTaskCreatePinnedToCore(loopLogicTask, "Controller::loopLogic", configMINIMAL_STACK_SIZE * 6, this, 3, &logicTaskHandle, 0);
}

void Controller::onScreenReady() { screenReady = true; }

void Controller::onTargetToggle() { settings.setVolumetricTarget(!settings.isVolumetricTarget()); }

void Controller::onTargetChange(ProcessTarget target) { settings.setVolumetricTarget(target == ProcessTarget::VOLUMETRIC); }

void Controller::connect() {
    lastPing = millis();
    connectStartTime = millis();
    pluginManager->trigger("controller:startup");

    setupWifi();
    setupBluetooth();
    pluginManager->on("ota:update:start", [this](Event const &) { this->updating = true; });
    pluginManager->on("ota:update:end", [this](Event const &) { this->updating = false; });

    updateLastAction();
    initialized = true;
}

#if !defined(GAGGIMATE_HEADLESS) && !defined(GAGGIMATE_SIM) && !defined(GM_WIDE_DISPLAY)
// NVS values for the cached panel detection result (GM-140) — only append, never renumber
enum PanelModel : uint8_t { PANEL_UNKNOWN = 0, PANEL_LILYGO = 1, PANEL_AMOLED = 2, PANEL_WAVESHARE = 3 };
#endif

// Hidden, so an interrupted copy still counts as an empty card and is retried on next boot.
static constexpr const char *SD_SEED_MARKER = "/.gm-seeding";

void Controller::seedSDCard() {
    if (!fs_util::isEmptyVolume(SD_MMC) && !SD_MMC.exists(SD_SEED_MARKER))
        return;
    ESP_LOGI(LOG_TAG, "Empty SD card, copying data from internal flash");
    File marker = SD_MMC.open(SD_SEED_MARKER, "w");
    if (marker)
        marker.close();
    bool ok = true;
    for (const char *dir : {"/p", "/h", "/m"}) {
        if (LittleFS.exists(dir))
            ok = fs_util::copyTree(LittleFS, SD_MMC, dir) && ok;
    }
    if (ok) {
        SD_MMC.remove(SD_SEED_MARKER);
        ESP_LOGI(LOG_TAG, "SD card seeded from internal flash");
    } else {
        ESP_LOGE(LOG_TAG, "Failed to seed SD card from internal flash, retrying next boot");
    }
}

void Controller::setupPanel() {
#if defined(GAGGIMATE_HEADLESS)
    driver = HeadlessDriver::getInstance(); // no panel, only the board's SD slot and controller UART
    driver->init();
#elif defined(GAGGIMATE_SIM)
#ifdef GM_SIM_WIDE_PANEL // fork: the wide display's own driver, on a stand-in for its panel (sim/panel/)
    driver = WideDriver::getInstance();
#else
    driver = SdlDriver::getInstance(); // desktop SDL panel
#endif
    driver->init();
#elif defined(GM_WIDE_DISPLAY)
    driver = WideDriver::getInstance();
    driver->init();
#else
    // The panel can't change after flashing, so cache the detection result in NVS
    // and skip the multi-second probing chain on subsequent boots (GM-140).
    Preferences panelPrefs;
    panelPrefs.begin("panel", false);
    uint8_t model = panelPrefs.getUChar("driver", PANEL_UNKNOWN);
    if (model != PANEL_UNKNOWN) {
        // Drop the cache before init so a crash here falls back to full detection
        panelPrefs.remove("driver");
        switch (model) {
        case PANEL_LILYGO:
            driver = LilyGoDriver::getInstance();
            break;
        case PANEL_AMOLED:
            if (AmoledDisplayDriver::getInstance()->selectVariant(panelPrefs.getChar("variant", -1)))
                driver = AmoledDisplayDriver::getInstance();
            break;
        case PANEL_WAVESHARE:
            driver = WaveshareDriver::getInstance();
            break;
        }
    }
    if (driver == nullptr) {
        if (LilyGoDriver::getInstance()->isCompatible()) {
            driver = LilyGoDriver::getInstance();
            model = PANEL_LILYGO;
        } else if (AmoledDisplayDriver::getInstance()->isCompatible()) {
            driver = AmoledDisplayDriver::getInstance();
            model = PANEL_AMOLED;
            panelPrefs.putChar("variant", AmoledDisplayDriver::getInstance()->getVariant());
        } else if (WaveshareDriver::getInstance()->isCompatible()) {
            driver = WaveshareDriver::getInstance();
            model = PANEL_WAVESHARE;
        } else {
            Serial.println("No compatible display driver found");
            delay(10000);
            ESP.restart();
        }
    }
    if (driver != nullptr && model == PANEL_AMOLED) {
        ESP_LOGI(LOG_TAG, "AMOLED/OLED driver loaded, setting indicators visibility to inside position");
        gaugeSetpointsInside = true;
    } else {
        ESP_LOGI(LOG_TAG, "Default LCD / LillyGo driver loaded, setting indicators visibility to outside position");
        gaugeSetpointsInside = false;
    }
    driver->init();
    panelPrefs.putUChar("driver", model);
    panelPrefs.end();
#endif
}

// Parse a comma-separated float string ("a,b,c,d") into `out`. Missing fields
// are left at `def` -- used so pump-model coeffs can carry NaN to signal
// two-point flow-measurement mode, and an absent PID Kf defaults to 0.
static void parseFloatCsv(const String &csv, float *out, size_t count, float def) {
    for (size_t i = 0; i < count; i++)
        out[i] = def;
    int start = 0;
    for (size_t i = 0; i < count; i++) {
        if (start > csv.length())
            break;
        int comma = csv.indexOf(',', start);
        String token = (comma < 0) ? csv.substring(start) : csv.substring(start, comma);
        token.trim();
        if (token.length() > 0)
            out[i] = token.toFloat();
        if (comma < 0)
            break;
        start = comma + 1;
    }
}

#ifdef GM_PUMP_DUTY
// A cleaning or tool program in a phase longer than the pump may run at full power (fork/display/PumpDuty.h, #675).
static bool longPumpRun(Process *process) {
    if (process->getType() != MODE_BREW)
        return false;
    const auto *brew = static_cast<BrewProcess *>(process);
    return pump_duty::longRun(brew->profile.utility, brew->currentPhase.duration);
}
#endif

#ifdef GM_GROUP_WARMUP
// The boost warm-up of the group head (fork/display/GroupWarmup.h, #380). One controller per module, so file scope.
namespace {
group_warmup::Warmup groupWarmup;
std::atomic<float> groupWarmupRate{0.0f}; // the boiler's full-power rise, C/s; setHeaterSettings() may run on another task
std::atomic<bool> groupWarmupConfigured{false};
float groupWarmupBoiler = 0.0f; // the raw boiler reading, before the Temperature Offset
group_warmup::Phase groupWarmupLogged = group_warmup::Phase::Idle;
} // namespace
#endif

#ifdef GM_BREW_GUARD
// The boiler's temperature at the start of a shot (fork/display/BrewGuard.h, #470). Used under processMutex.
namespace {
brew_guard::Cooling cooling;
brew_guard::FallEstimate boilerFall{5000}; // over the last minute, with nothing cooling the boiler
bool brewAsked = false;                    // a start was answered with a question
unsigned long brewAskedAt = 0;
String brewAskedProfile;

// Water through the group head, as opposed to the pump tools' runs through the steam wand.
bool drawsThroughGroup(const Profile &profile) {
    return std::any_of(profile.phases.begin(), profile.phases.end(), [](const Phase &phase) { return phase.valve != 0; });
}
} // namespace
#endif

void Controller::setupBluetooth() {
    // Boards plugged onto the controller PCB also offer a wired link; whichever link connects first is used.
    if (driver->supportsUART()) {
        const UartConf uart = driver->getUARTConf();
        comms.enableUart(uart.rxPin, uart.txPin);
    }
    // The wired link's transport exists now, and no task reads it yet: a plugin hooks onto it here (the fork's controller log).
    pluginManager->trigger("controller:link:setup");
    comms.init("GPBLC");
    comms.onSendFailed([this]() { requestStateResend(); });
    comms.onConnectionChanged([this](bool connected) {
        if (!connected)
            hardwareSessionReady = false;
#ifdef GM_AUTOTUNE_REST
        if (!connected) {
            std::lock_guard<std::mutex> lock(autotuneRestMutex);
            autotuneRest.linkLost();
        }
#endif
        tankLevelKnown = false;
        tofLevelKnown = false;
        steamLevelKnown = false;
        controlStateSent = false;
        settleResendAt = 0;
        if (connected) {
            waitingForController = false;
            applyConnectionPriority(true);
            requestStateResend();
#ifdef GM_SWITCH_RESYNC
            buttons.onLinkUp(millis()); // the switch states the controller reports next may be from its start (L-194)
#endif
        } else if (initialized) {
            pluginManager->trigger("controller:bluetooth:disconnect");
            waitingForController = true;
            // End the running process too: setMode() alone would leave a brew active in standby, and after the reconnect
            // updateControl() would command its valve and pump again while the UI showed standby (L-158). Same as onError().
            activateStandby();
            applyConnectionPriority(true);
        }
    });
    comms.onSystemInfo([this](const char *hardware, const char *version, uint32_t protocolVersion, bool dimming, bool pressure,
                              bool ledControl, bool tof, bool dualBoiler, vector<uint32_t> addons) {
        onSystemInfo(hardware, version, protocolVersion, dimming, pressure, ledControl, tof, dualBoiler, addons);
    });
    comms.onIncompatibleController([this](const String &info) { onIncompatibleController(info); });
    pluginManager->on("ota:update:start", [this](Event const &event) {
        // A wired controller link needs no radio time, so the download keeps its Wi-Fi share.
        if (event.getString("component") != "display" && comms.getLinkType() != LinkType::Uart) {
            connLowLatency = true;
            comms.setLowLatency(true);
            esp_coex_preference_set(ESP_COEX_PREFER_BT);
        }
    });
    pluginManager->on("ota:update:end", [this](Event const &) { applyConnectionPriority(true); });
    pluginManager->on("history:shot:recorded", [this](Event const &) { comms.tare(); });
    pluginManager->on("controller:brew:prestart", [this](Event const &) { comms.tareHardwareScale(); });
    pluginManager->on("controller:grind:start", [this](Event const &) { comms.tareHardwareScale(); });
    comms.onSensorData([this](float temp, float temp2, float pressure, float puckFlow, float pumpFlow, float puckResistance,
                              float pumpPower, float heaterPower, float waterPumped) {
        onTempRead(temp);
#ifdef GM_GROUP_WARMUP
        groupWarmupBoiler = temp;
#endif
        onPressureRead(pressure);
        this->currentSteamTemp = temp2;
        this->currentPuckFlow = puckFlow;
        this->currentPumpFlow = pumpFlow;
        this->currentPumpPower = pumpPower;
        this->currentHeaterPower = heaterPower;
        this->currentPuckResistance = puckResistance;
        this->currentWaterPumped = waterPumped;
#ifdef GM_AUTOTUNE_REST
        {
            std::lock_guard<std::mutex> lock(autotuneRestMutex);
            autotuneRest.report(heaterPower, pumpPower, millis());
        }
#endif
        pluginManager->trigger("pump:puck-flow:change", "value", puckFlow);
        pluginManager->trigger("pump:flow:change", "value", pumpFlow);
        pluginManager->trigger("pump:puck-resistance:change", "value", puckResistance);
        pluginManager->trigger("pump:volume:change", "value", waterPumped);
    });
    comms.onMachineHardware([this](uint32_t hash, bool ready, bool error) {
        const bool wasReady = isMachineHardwareReady();
        appliedHardwareHash = hash;
        hardwareSessionReady = ready;
        hardwareConfigurationError = error;
        if (!wasReady && isMachineHardwareReady() && !error)
            requestStateResend();
    });
    comms.onTankLevel([this](bool present, bool full) {
        tankLevelPresent = present;
        tankLevelOK = full;
        tankLevelKnown = present;
    });
    comms.onSteamLevel([this](bool low) { onSteamLevelRead(low); });
    comms.onButtonState([this](uint8_t index, bool pressed) {
        if (index == 3) {
            onSteamLevelRead(pressed);
            return;
        }
        ESP_LOGV(LOG_TAG, "Button %d changed to %d", index, pressed);
        buttons.setConfig(buttonConfig()); // settings may have changed since the last edge
        buttons.onRawState(index, pressed, millis());
    });
    comms.onError([this](int error) {
        // Autotune timeout = info-level, not runaway. Controller already
        // preserved NVS PID. Clear autotuning flag, fire dedicated Web UI
        // event. Don't latch this->error (would gate future setupBluetooth).
        if (error == ERROR_CODE_AUTOTUNE_TIMEOUT) {
            ESP_LOGW(LOG_TAG, "Autotune timed out — previous PID preserved");
            autotuning = false;
            pluginManager->trigger("controller:autotune:failed");
            return;
        }
        if (error != ERROR_CODE_TIMEOUT && error != this->error) {
            this->error = error;
            deactivate();
            setMode(MODE_STANDBY);
            pluginManager->trigger(F("controller:error"));
            ESP_LOGE(LOG_TAG, "Received error %d", error);
        }
    });
    comms.onAutotuneResult([this](float Kp, float Ki, float Kd, float Kf, float delayS, float lagS, float rate) {
        ESP_LOGI(LOG_TAG,
                 "Received autotune values: Kp=%.3f, Ki=%.3f, Kd=%.3f, Kf=%.3f (combined); delay %.2f s, lag %.2f s, %.3f C/s",
                 Kp, Ki, Kd, Kf, delayS, lagS, rate);
        // Guard: older controller firmware could emit zero/NaN gains (#672
        // class). Reject — keep existing PID, surface as "Autotune Failed".
        if (!std::isfinite(Kp) || !std::isfinite(Ki) || !std::isfinite(Kd) || !std::isfinite(Kf) || Kp <= 0.0f ||
            (Kp + Ki + Kd) <= 0.0f) {
            ESP_LOGW(LOG_TAG, "Rejecting autotune result: invalid gains, preserving existing PID");
            autotuning = false;
            pluginManager->trigger("controller:autotune:failed");
            return;
        }
        char pid[64];
        // Store in simplified format with combined Kf
        snprintf(pid, sizeof(pid), "%.3f,%.3f,%.3f,%.3f", Kp, Ki, Kd, Kf);
        settings.setPid(String(pid));
        // The boiler's step response the gains came from, which the controller can use for its own checks; a controller
        // that does not send it leaves zeros, and the step response of an earlier autotune no longer matches the gains.
        char step[48] = "";
        if (std::isfinite(delayS) && std::isfinite(lagS) && std::isfinite(rate) && delayS > 0.0f && lagS > 0.0f && rate > 0.0f)
            snprintf(step, sizeof(step), "%.3f,%.3f,%.4f", delayS, lagS, rate);
        settings.setBoilerStepResponse(String(step));
        setHeaterSettings(); // the controller already runs the new gains; this brings it the step response
        pluginManager->trigger("controller:autotune:result");
        autotuning = false;
    });
    comms.onVolumetricMeasurement([this](float value) {
        // The controller's volumetric channel now carries only the pump-derived
        // flow estimate; the hardware scale reports via onScaleMeasurement below.
        onVolumetricMeasurement(value, VolumetricMeasurementSource::FLOW_ESTIMATION);
    });
    comms.onScaleMeasurement([this](float value, float cell1Weight, float cell2Weight, bool cell1Valid, bool cell2Valid) {
        hardwareScaleCell1Weight.store(normalizeWeightForDisplay(cell1Weight));
        hardwareScaleCell2Weight.store(normalizeWeightForDisplay(cell2Weight));
        hardwareScaleCell1Valid.store(cell1Valid);
        hardwareScaleCell2Valid.store(cell2Valid);
        // An unavailable/faulted controller-side scale sends invalid cell flags.
        // Do not treat that sentinel message as fresh weight data; otherwise the
        // display-side health timeout can never expire.
        if (cell1Valid && cell2Valid) {
            onVolumetricMeasurement(value, VolumetricMeasurementSource::HARDWARE);
        }
    });
    comms.onTofMeasurement([this](uint32_t value) {
        if (value >= 0xFFFF) {
            tofLevelKnown = false;
            return;
        }
        tofDistance = static_cast<int>(value);
        lastTofReading = millis();
        tofLevelKnown = true;
        ESP_LOGV(LOG_TAG, "Received new TOF distance: %d", tofDistance);
        pluginManager->trigger("controller:tof:change", "value", tofDistance);
    });
    pluginManager->trigger("controller:bluetooth:init");
}

void Controller::onSystemInfo(const char *hardware, const char *version, uint32_t protocolVersion, bool dimming, bool pressure,
                              bool ledControl, bool tof, bool dualBoiler, vector<uint32_t> addons) {
    const bool mismatch = protocolVersion != gm_proto::PROTOCOL_VERSION;
    systemInfo = SystemInfo{.hardware = String(hardware),
                            .version = String(version),
                            .capabilities =
                                SystemCapabilities{
                                    .dimming = dimming,
                                    .pressure = pressure,
                                    .ledControl = ledControl,
                                    .tof = tof,
                                    .dualBoiler = dualBoiler,
                                    .addons = addons,
                                },
                            .protocolVersion = protocolVersion,
                            .protocolMismatch = mismatch};
    systemInfo.capabilities.hwScale = systemInfo.capabilities.hasAddon(ADDON_HW_SCALE);
    ESP_LOGI(LOG_TAG, "System info: %s %s (proto=%u local=%u dm=%d ps=%d led=%d tof=%d, db=%d)", hardware, version,
             protocolVersion, gm_proto::PROTOCOL_VERSION, dimming, pressure, ledControl, tof, dualBoiler);
    if (mismatch) {
        ESP_LOGW(LOG_TAG, "Protocol version mismatch: controller=%u display=%u -- control inhibited, OTA only", protocolVersion,
                 gm_proto::PROTOCOL_VERSION);
        pluginManager->trigger("controller:protocol:mismatch", "value", static_cast<int>(protocolVersion));
    } else {
        setPressureScale();
        setMachineHardware();
        setScaleFactors();
        setHeaterSettings();
        setPumpModelCoeffs();
        configResendUntil = millis() + CONFIG_RESEND_WINDOW_MS;
        lastConfigResend = millis();
        settleResendAt = millis() + STATE_SETTLE_RESEND_MS;
    }

    if (!loaded) {
        loaded = true;
        if (!mismatch && settings.getStartupMode() == MODE_STANDBY)
            activateStandby();
        pluginManager->trigger("controller:ready");
        setAutomaticMode(settings.getStartupMode());
    }
    pluginManager->trigger("controller:bluetooth:connect");
}

void Controller::onIncompatibleController(const String &infoJson) {
    waitingForController = false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, infoJson);
    if (err) {
        ESP_LOGW(LOG_TAG, "Incompatible controller, no readable info (%s)", err.c_str());
        onSystemInfo("Legacy controller", "0.0.0", 0, false, false, false, false, false, {});
        return;
    }
    String hardware = doc["hw"].as<String>();
    String version = doc["v"].as<String>();
    if (hardware.isEmpty())
        hardware = "Legacy controller";
    if (version.isEmpty())
        version = "0.0.0";
    onSystemInfo(hardware.c_str(), version.c_str(), 0, doc["cp"]["dm"].as<bool>(), doc["cp"]["ps"].as<bool>(),
                 doc["cp"]["led"].as<bool>(), doc["cp"]["tof"].as<bool>(), false, {});
    systemInfo.capabilities.hwScale = doc["cp"]["hs"].as<bool>();
}

void Controller::setupWifi() {
    // Generate and persist a WPA2 AP password on first start
    if (settings.getWifiApPassword().isEmpty()) {
        settings.setWifiApPassword(generateShortID(DEFAULT_WIFI_AP_PASSWORD_LENGTH));
    }

    if (settings.getWifiSsid() != "" && settings.getWifiPassword() != "") {
        WiFi.setHostname(settings.getMdnsName().c_str());
        const bool radioReady = WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE, INADDR_NONE);

        WiFi.onEvent(
            [this](WiFiEvent_t, WiFiEventInfo_t info) {
                const auto &g = info.got_ip.ip_info;
                const uint32_t ip = g.ip.addr;
                const uint32_t gw = g.gw.addr;
                ESP_LOGI(LOG_TAG, "STA got IP: %u.%u.%u.%u gw=%u.%u.%u.%u", (unsigned)(ip & 0xff), (unsigned)((ip >> 8) & 0xff),
                         (unsigned)((ip >> 16) & 0xff), (unsigned)((ip >> 24) & 0xff), (unsigned)(gw & 0xff),
                         (unsigned)((gw >> 8) & 0xff), (unsigned)((gw >> 16) & 0xff), (unsigned)((gw >> 24) & 0xff));
                wifiConnectedPending = true;
            },
            WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_GOT_IP);
        WiFi.onEvent(
            [](WiFiEvent_t, WiFiEventInfo_t info) {
                const auto &c = info.wifi_sta_connected;
                ESP_LOGI(LOG_TAG, "STA connected: ssid=%.*s bssid=%02x:%02x:%02x:%02x:%02x:%02x ch=%u authmode=%u",
                         (int)c.ssid_len, c.ssid, c.bssid[0], c.bssid[1], c.bssid[2], c.bssid[3], c.bssid[4], c.bssid[5],
                         c.channel, c.authmode);
            },
            WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_CONNECTED);
        WiFi.onEvent(
            [this](WiFiEvent_t, WiFiEventInfo_t info) {
                const auto &d = info.wifi_sta_disconnected;
                const char *name = WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(d.reason));
                ESP_LOGW(LOG_TAG, "STA disconnected: reason=%u (%s) bssid=%02x:%02x:%02x:%02x:%02x:%02x ssid=%.*s", d.reason,
                         name && *name ? name : "vendor/unknown", d.bssid[0], d.bssid[1], d.bssid[2], d.bssid[3], d.bssid[4],
                         d.bssid[5], (int)d.ssid_len, d.ssid);
                wifiDisconnectedPending = true;
            },
            WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
        WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { ESP_LOGW(LOG_TAG, "STA lost IP"); },
                     WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_LOST_IP);
        WiFi.onEvent(
            [](WiFiEvent_t, WiFiEventInfo_t info) {
                ESP_LOGW(LOG_TAG, "STA authmode changed: %u -> %u", info.wifi_sta_authmode_change.old_mode,
                         info.wifi_sta_authmode_change.new_mode);
            },
            WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_AUTHMODE_CHANGE);
        WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
        WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
        WiFi.begin(settings.getWifiSsid(), settings.getWifiPassword());
        WiFi.setTxPower(WIFI_POWER_19_5dBm);
        wifiJoinStartedAt = millis();
        // The start goes on, so that the controller link does not wait for the network; pollWifiJoin() follows the join.
        wifiJoining = true;
        // Before loop() can report the join: mDNS advertises the ID from that event.
        loadIdentity(radioReady);
    } else {
        loadIdentity(WiFi.mode(WIFI_STA));
        scanForApChannel();
    }

    pluginManager->on("ota:update:start", [this](Event const &) { this->updating = true; });
    pluginManager->on("ota:update:end", [this](Event const &) { this->updating = false; });
}

// The scan runs beside the start; pollWifiJoin() opens the access point when it is through.
void Controller::scanForApChannel() {
    WiFi.scanDelete();
    WiFi.scanNetworks(true, true); // hidden networks take air time too
    apScanStartedAt = millis();
    apSearch = ApSearch::Scanning;
}

// Runs from the main loop, one step a call, until the access point is open on the channel found.
void Controller::searchApChannel() {
    if (isApConnection && (isActive() || updating || WiFi.softAPgetStationNum() > 0)) {
        WiFi.scanDelete();
        apSearch = ApSearch::None;
        apChannelWatch.start(millis());
        return;
    }
    if (apSearch == ApSearch::Scanning) {
        const int found = WiFi.scanComplete(); // negative when it failed or is not through
        if (found == WIFI_SCAN_RUNNING && millis() - apScanStartedAt < WIFI_AP_SCAN_TIMEOUT_MS)
            return;
        apChannel.startSearch();
        for (int i = 0; i < found; i++)
            apChannel.add(WiFi.channel(i), WiFi.RSSI(i));
        WiFi.scanDelete();
        ESP_LOGI(LOG_TAG, "Access point scan: %d networks", found);
        apMeasured = 0;
        apSearch = ApSearch::Measuring;
        return;
    }
    if (isActive() || updating) // the measurements and the opening of the access point would hold it up
        return;
    if (apMeasured < ApChannel::COUNT * ApChannel::ROUNDS) {
        const size_t candidate = apMeasured++ % ApChannel::COUNT;
        const uint8_t channel = ApChannel::CANDIDATES[candidate];
        const int noise = channelNoise(channel);
        ESP_LOGI(LOG_TAG, "Noise on channel %u: %d dBm", channel, noise);
        apChannel.addNoise(candidate, noise);
        return;
    }
    apSearch = ApSearch::None;
    if (!isApConnection) {
        startAccessPoint(apChannel.best());
        if (settings.getWifiSsid() != "" && settings.getWifiPassword() != "")
            homeWifiRetry.start(millis(), homeWifiUnusable);
    } else {
        if (!apChannel.allLoud() && apChannel.best() != apChannelInUse) // without a quiet one a move gains nothing
            openAccessPoint(apChannel.best());
    }
    apChannelWatch.start(millis());
}

void Controller::pollWifiJoin() {
    if (apSearch != ApSearch::None) {
        searchApChannel();
        return;
    }
    if (isApConnection) {
        // A process or an update needs the radio, or its timing, more than the home network does.
        switch (
            homeWifiRetry.update(millis(), WiFi.softAPgetStationNum() > 0, isActive() || updating, homeWifiAnswer.answered())) {
        case HomeWifiRetry::Action::Begin:
            ESP_LOGI(LOG_TAG, "Trying the home WiFi again");
            WiFi.begin(settings.getWifiSsid(), settings.getWifiPassword());
            break;
        case HomeWifiRetry::Action::Ask:
            homeWifiAnswer.ask();
            break;
        case HomeWifiRetry::Action::Accept:
            leaveAccessPoint();
            return;
        case HomeWifiRetry::Action::GiveUp:
            if (WiFi.status() == WL_CONNECTED)
                ESP_LOGI(LOG_TAG, "Home WiFi joined, but it does not answer");
            WiFi.disconnect();
            break;
        case HomeWifiRetry::Action::None:
            break;
        }
        const bool inUse = WiFi.softAPgetStationNum() > 0 || isActive() || updating;
        if (!inUse && !homeWifiRetry.isTrying())
            returnToApChannel();
        if (apChannelWatch.isDue(millis(), inUse, homeWifiRetry.isTrying())) {
            const int noise = channelNoise(apChannelInUse);
            ESP_LOGI(LOG_TAG, "Noise on the access point's channel %u: %d dBm", apChannelInUse, noise);
            if (apChannelWatch.measured(noise)) {
                apChannel.markLoud(apChannelInUse);
                scanForApChannel();
            }
        }
        return;
    }
    if (!wifiJoining) {
        const bool busy = isActive() || updating;
        if (homeWifiUse.shouldAsk(millis(), homeWifiAnswer.answered(), busy))
            homeWifiAnswer.ask();
        homeWifiUnusable = homeWifiUse.isUnusable();
        const bool lost = homeWifiLoss.isLost(millis(), WiFi.status() == WL_CONNECTED, busy);
        if (lost || (homeWifiUnusable && !busy)) {
            ESP_LOGI(LOG_TAG, "Home WiFi %s, opening the access point", homeWifiUnusable ? "does not answer" : "is lost");
            giveUpHomeWifi();
        }
        return;
    }
    if (WiFi.status() == WL_CONNECTED) {
        wifiJoining = false;
        onWifiJoined();
    } else if (millis() - wifiJoinStartedAt >= WIFI_CONNECT_TIMEOUT_MS) {
        wifiJoining = false;
        ESP_LOGI(LOG_TAG, "Timed out while connecting to WiFi");
        giveUpHomeWifi();
    }
}

void Controller::giveUpHomeWifi() {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, true); // the radio stays on: Bluetooth runs by now, and the access point follows
    scanForApChannel();
}

// The home Wi-Fi works again while the access point is open: from here on as after a join at the start.
void Controller::leaveAccessPoint() {
    ESP_LOGI(LOG_TAG, "Home WiFi is back, closing the access point");
    homeWifiRetry.stop();
    isApConnection = false;
    WiFi.softAPdisconnect(true);
    WiFi.setAutoReconnect(true);
    onWifiJoined();
    pluginManager->trigger("controller:wifi:connect", "AP", 0);
}

void Controller::onWifiJoined() {
    homeWifiUse.start(millis());
    ESP_LOGI(LOG_TAG, "Connected to %s with IP address %s", settings.getWifiSsid().c_str(), WiFi.localIP().toString().c_str());
    configTzTime(resolve_timezone(settings.getTimezone()), NTP_SERVER);
    setenv("TZ", resolve_timezone(settings.getTimezone()), 1);
    tzset();
    sntp_set_sync_mode(SNTP_SYNC_MODE_SMOOTH);
    sntp_setservername(0, NTP_SERVER);
    sntp_init();
}

// A try for the home Wi-Fi takes the access point along to that network's channel and leaves it there when the join fails.
void Controller::returnToApChannel() {
    if (millis() - apChannelReturnedAt < 1000 || WiFi.scanComplete() == WIFI_SCAN_RUNNING) // a scan visits every channel
        return;
    apChannelReturnedAt = millis();
    const uint8_t channel = WiFi.channel();
    if (channel == apChannelInUse)
        return;
    const esp_err_t result = esp_wifi_set_channel(apChannelInUse, WIFI_SECOND_CHAN_NONE);
    ESP_LOGI(LOG_TAG, "Access point back from channel %u to %u: %s", channel, apChannelInUse, esp_err_to_name(result));
}

bool Controller::openAccessPoint(uint8_t channel) {
    const String apPassword = settings.getWifiApPassword();
    // WPA2 requires >= 8 chars; fall back to an open AP if somehow shorter.
    const bool secured = apPassword.length() >= WIFI_AP_PASSWORD_MIN_LENGTH;
    apChannelInUse = channel;
    ESP_LOGI(LOG_TAG, "Access point channel %u", channel);
    return WiFi.softAP(apSsid().c_str(), secured ? apPassword.c_str() : nullptr, channel);
}

void Controller::startAccessPoint(uint8_t channel) {
    isApConnection = true;
    const String apPassword = settings.getWifiApPassword();
    const bool secured = apPassword.length() >= WIFI_AP_PASSWORD_MIN_LENGTH;
    // APSTA keeps a station for setup-wizard network scans and for homeWifiRetry
    WiFi.setAutoReconnect(false);
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAPConfig(WIFI_AP_IP, WIFI_AP_IP, WIFI_SUBNET_MASK);
    const String ssid = apSsid();
    const bool radioReady = openAccessPoint(channel);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    if (!radioReady)
        ESP_LOGE(LOG_TAG, "The access point did not start");
    // Credentials block so headless users can read the AP login from serial.
    ESP_LOGI(LOG_TAG, "========================================");
    ESP_LOGI(LOG_TAG, "  WiFi Access Point started");
    ESP_LOGI(LOG_TAG, "  SSID:     %s", ssid.c_str());
    if (secured) {
        ESP_LOGI(LOG_TAG, "  Password: %s", apPassword.c_str());
    } else {
        ESP_LOGI(LOG_TAG, "  Password: <open network>");
    }
    ESP_LOGI(LOG_TAG, "  Web UI:   http://%s/", WIFI_AP_IP.toString().c_str());
    ESP_LOGI(LOG_TAG, "========================================");
    loadIdentity(radioReady);
    // Joining a network reaches controller:wifi:connect through STA_GOT_IP and loop(); an access point has no such event.
    pluginManager->trigger("controller:wifi:connect", "AP", 1);
}

void Controller::loadIdentity(bool radioReady) {
    // A stored UUID can be read offline. Generating one requires entropy from the active Wi-Fi radio.
    if (!identity.begin(radioReady))
        ESP_LOGE(LOG_TAG, "Device identity unavailable; continuing without discovery ID");
}

void Controller::loop() {
    pollWifiJoin();

    // Act on WiFi link-state changes flagged by the (small-stack) event task here
    // on the main loop. Disconnect before connect so a flap is ordered correctly.
    if (wifiDisconnectedPending) {
        wifiDisconnectedPending = false;
        if (isApConnection)
            homeWifiRetry.failed(millis()); // the access point is what the plugins are connected to, and it stays
        else
            pluginManager->trigger("controller:wifi:disconnect");
    }
    if (wifiConnectedPending) {
        wifiConnectedPending = false;
        if (!isApConnection)
            pluginManager->trigger("controller:wifi:connect", "AP", 0);
        else if (WiFi.status() == WL_CONNECTED) // not for a join that came just as the start gave up
            homeWifiRetry.joined(millis());
    }

    warnings.loop();
    pluginManager->loop();
    profileManager->readAhead();
    buttons.loop(millis()); // deferred combo presses + long-press timing

    if (screenReady && !initialized) {
        connect();
    }

    if (initialized) {
        comms.loop(); // drive the comms send pump + retransmit
        // Stop + tare go out on the fast interval; the switch back starts only once the link is quiet (or after a cap).
        if (relaxPending && (comms.isIdle() || millis() - relaxRequestedAt > RELAX_TIMEOUT_MS)) {
            relaxPending = false;
            std::lock_guard<std::recursive_mutex> guard(processMutex);
            applyConnectionPriority();
        }
    }

    unsigned long now = millis();

    // A config burst right after a reconnect can be lost in the unstable BLE window,
    // and a spurious ACK then stops the reliable layer retrying. Re-send until it lands.
    if (comms.isConnected() && now < configResendUntil && (now - lastConfigResend) >= CONFIG_RESEND_INTERVAL_MS) {
        setPressureScale();
        // Retry the hardware handshake too: until accepted, the controller
        // deliberately ignores boiler commands. Matching ready settings are skipped.
        setMachineHardware();
        setHeaterSettings();
        setPumpModelCoeffs();
        lastConfigResend = now;
    }

    // Frames sent right after a connect can get lost, so re-send the full state once the link has settled.
    if (settleResendAt != 0 && now >= settleResendAt) {
        settleResendAt = 0;
        requestStateResend();
    }
    // A dropped frame, a reconnect or the settle timer asked for a full state re-send (control + plugin state such as LEDs).
    if (comms.isConnected() && stateResendPending.exchange(false)) {
        controlStateSent = false;
        pluginManager->trigger("controller:state:resend");
    }

    // If BLE scanning has been running for a while without finding the controller,
    // notify the UI so it can update the startup label accordingly.
    if (!waitingForController && initialized && !comms.isConnected() &&
        (now - connectStartTime) > CONTROLLER_WAITING_TIMEOUT_MS) {
        waitingForController = true;
        pluginManager->trigger("controller:bluetooth:waiting");
    }

    if (forgetControllerRequested.exchange(false)) {
        ESP_LOGW(LOG_TAG, "Forgetting paired controller on user request");
        comms.clearBonds();
    }

    if (comms.isReadyForConnection() && comms.connectToServer()) {
        waitingForController = false;
    }
}

void Controller::loopLogic() {
    if (isErrorState()) {
        loopControl();
        return;
    }

    // Check if steam is ready
    if (mode == MODE_STEAM && !steamReady && currentTemp + 5.f > getTargetTemp()) {
        activate();
        steamReady = true;
    }

    // Process lifecycle under the lock (GM-147); events and NVS writes deferred past unlock.
    std::vector<const char *> events;
    double newBrewDelay = -1.0;
    double newGrindDelay = -1.0;
    bool processEnded = false;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);

        // Handle current process
        if (currentProcess != nullptr) {
            updateLastAction();
            if (currentProcess->getType() == MODE_BREW) {
                auto brewProcess = static_cast<BrewProcess *>(currentProcess.get());
                brewProcess->updatePressure(pressure);
                brewProcess->updateFlow(currentPumpFlow);
                brewProcess->updateWaterPumped(currentWaterPumped);
            }
            currentProcess->progress();
            if (!isActiveLocked()) {
                deactivateLocked(events);
                processEnded = true;
            }
        }
#ifdef GM_BREW_GUARD
        if (updateCoolingLocked()) {
            deactivateLocked(events);
            processEnded = true;
        }
#endif

        // Handle last process - Calculate auto delay
        if (lastProcess != nullptr && !lastProcess->isComplete()) {
            lastProcess->progress();
        }
        if (lastProcess != nullptr && lastProcess->isComplete() && !processCompleted && settings.isDelayAdjust()) {
            processCompleted = true;
            if (lastProcess->getType() == MODE_BREW) {
                if (auto *brewProcess = static_cast<BrewProcess *>(lastProcess.get());
                    brewProcess->target == ProcessTarget::VOLUMETRIC) {
                    newBrewDelay = brewProcess->getNewDelayTime();
                }
            } else if (lastProcess->getType() == MODE_GRIND) {
                if (auto *grindProcess = static_cast<GrindProcess *>(lastProcess.get());
                    grindProcess->target == ProcessTarget::VOLUMETRIC) {
                    newGrindDelay = grindProcess->getNewDelayTime();
                }
            }
        }
    }
    if (processEnded)
        afterDeactivate();
    dispatchEvents(events);
    if (newBrewDelay >= 0) {
        settings.setBrewDelay(newBrewDelay);
    }
    if (newGrindDelay >= 0) {
        settings.setGrindDelay(newGrindDelay);
    }

    unsigned long now = millis();

    if (grindActiveUntil != 0 && now > grindActiveUntil)
        deactivateGrind();
    if (mode != MODE_STANDBY && settings.getStandbyTimeout() > 0 && now > lastAction + settings.getStandbyTimeout())
        activateStandby();
#ifdef GM_AUTOTUNE_REST
    pollWaitingAutotune();
#endif

    loopControl();
}

void Controller::loopControl() {
    if (initialized) {
        unsigned long now = millis();

        // Keepalive: updateControl() only sends control deltas now, so a steady-state
        // session would otherwise go silent. A periodic ping keeps the controller's
        // connection watchdog fed (sent in all states, including error). Skip it for
        // an incompatible controller -- it can't parse the frame anyway.
        if (comms.isConnected() && !systemInfo.protocolMismatch && now - lastPing >= PING_INTERVAL) {
            comms.sendPing();
            lastPing = now;
        }

        updateControl();
    }
}

bool Controller::isUpdating() const { return updating; }

bool Controller::isAutotuning() const { return autotuning; }

bool Controller::isReady() const { return !isUpdating() && !isErrorState() && !isAutotuning() && isMachineHardwareReady(); }

const char *systemStateKey(SystemState state) {
    static const char *const KEYS[] = {"starting", "waiting", "ready", "updating", "autotuning", "mismatch", "error"};
    return KEYS[state];
}

SystemState Controller::getSystemState() const {
    if (isUpdating())
        return SYSTEM_UPDATING;
    if (isAutotuning())
        return SYSTEM_AUTOTUNING;
    if (systemInfo.protocolMismatch)
        return SYSTEM_PROTOCOL_MISMATCH;
    if (isErrorState())
        return SYSTEM_ERROR;
    if (!comms.isConnected())
        return loaded || waitingForController ? SYSTEM_WAITING_CONTROLLER : SYSTEM_STARTING; // lost vs never had it
    return SYSTEM_READY;
}

String Controller::getSystemStateMessage() const {
    switch (getSystemState()) {
    case SYSTEM_UPDATING:
        return "Updating...";
    case SYSTEM_AUTOTUNING:
        return "Autotuning...";
    case SYSTEM_PROTOCOL_MISMATCH:
        return systemInfo.protocolVersion > gm_proto::PROTOCOL_VERSION ? "Version mismatch, update display"
                                                                       : "Version mismatch, update controller";
    case SYSTEM_ERROR:
#ifdef GM_CONTROLLER_SLOTS
        // Only the fork's STM32 controller, the one this module serves, sends this error; it clears by itself (L-199).
        if (error == ERROR_CODE_PRESSURE_SENSOR)
            return "Pressure sensor error";
        // Also the fork's STM32 controller only: the pump's zero-cross stopped with the pump on, and it holds every output
        // off until it restarts (L-196).
        if (error == ERROR_CODE_ZERO_CROSS)
            return "Pump zero-cross lost, restart...";
        // The heater ran hard and the boiler's reading did not rise; it holds every output off until it restarts (#352).
        if (error == ERROR_CODE_HEATER_RISE)
            return "Boiler not heating, check thermocouple";
#endif
        return error == ERROR_CODE_RUNAWAY ? "Temperature error, restart..." : "Unknown error";
    case SYSTEM_WAITING_CONTROLLER:
        return "Waiting for controller...";
    case SYSTEM_STARTING:
        return "Starting...";
    default:
        return "";
    }
}

bool Controller::isVolumetricAvailable() const {
#ifdef NIGHTLY_BUILD
    return isBluetoothScaleHealthy() || isHardwareScaleHealthy() || systemInfo.capabilities.dimming;
#else
    return isBluetoothScaleHealthy() || isHardwareScaleHealthy();
#endif
}

void Controller::autotune(int testTime, int samples, int heaterWattage) {
    if (isActive() || !isReady()) {
        return;
    }
    if (mode != MODE_STANDBY) {
        activateStandby();
    }
    autotuning = true;
#ifdef GM_AUTOTUNE_REST
    // The module counts as autotuning from here on; pollWaitingAutotune() sends the request once the boiler is at rest.
    {
        std::lock_guard<std::mutex> lock(autotuneRestMutex);
        autotuneRest.request({testTime, samples, heaterWattage}, millis());
    }
#else
    comms.sendAutotune(testTime, samples, heaterWattage);
#endif
    pluginManager->trigger("controller:autotune:start");
}

#ifdef GM_AUTOTUNE_REST
// The events go out without the lock: their handlers may call back into the controller.
void Controller::pollWaitingAutotune() {
    AutotuneRest::Request request{};
    AutotuneRest::Step step;
    {
        std::lock_guard<std::mutex> lock(autotuneRestMutex);
        if (!autotuning)
            autotuneRest.drop(); // the result or the timeout of an earlier autotune came in and ended the state
        step = autotuneRest.poll(millis(), request);
    }
    if (step == AutotuneRest::Step::Start) {
        ESP_LOGI(LOG_TAG, "Boiler at rest: starting the autotune");
        comms.sendAutotune(request.testTime, request.samples, request.heaterWattage);
    } else if (step == AutotuneRest::Step::GiveUp) {
        ESP_LOGW(LOG_TAG, "Autotune not started: heater and pump did not stay off for %lu s",
                 static_cast<unsigned long>(AutotuneRest::REST_MS / 1000));
        autotuning = false;
        pluginManager->trigger("controller:autotune:failed");
    }
}

bool Controller::isAutotuneWaiting() const {
    std::lock_guard<std::mutex> lock(autotuneRestMutex);
    return autotuneRest.isWaiting();
}

void Controller::dropWaitingAutotune() {
    {
        std::lock_guard<std::mutex> lock(autotuneRestMutex);
        if (!autotuneRest.drop())
            return;
    }
    ESP_LOGI(LOG_TAG, "Autotune dropped before it started: the mode changed");
    autotuning = false;
    pluginManager->trigger("controller:autotune:failed");
}
#endif

void Controller::startProcess(Process *process) {
    std::unique_ptr<Process> owned(process);
    if (!isMachineHardwareReady()) {
        return;
    }
    std::vector<const char *> events;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        startProcessLocked(std::move(owned), events);
    }
    updateControl(); // queue the pump/valve command now instead of on the next logic cycle
    dispatchEvents(events);
}

void Controller::startProcessLocked(std::unique_ptr<Process> process, std::vector<const char *> &events) {
    if (isActiveLocked() || !isReady()) {
        return;
    }
#ifdef GM_BREW_GUARD
    if (standbyAfterCooling)
        return;
#endif
    processCompleted = false;
#ifdef GM_BREW_GUARD
    cooling.stopped(millis());
    cooling.forget();  // how it ended is old news once something else runs
    brewAsked = false; // answered on a screen: the next press of the brew switch asks again
#endif
    this->currentProcess = std::move(process);
    applyConnectionPriority(); // shot started -> tight BLE interval
    events.push_back("controller:process:start");
    updateLastAction();
}

void Controller::dispatchEvents(const std::vector<const char *> &events) {
    for (const auto *eventId : events) {
        pluginManager->trigger(eventId);
    }
}

void Controller::applyConnectionPriority(bool force) {
    const bool lowLatency = currentProcess != nullptr;
    if (force || lowLatency != connLowLatency) {
        connLowLatency = lowLatency;
        comms.setLowLatency(lowLatency);
        const LinkType link = comms.getLinkType();
        if (link == LinkType::None)
            esp_coex_preference_set(ESP_COEX_PREFER_BALANCE); // searching must not lose every radio conflict to Wi-Fi
        else
            esp_coex_preference_set(lowLatency && link == LinkType::Ble ? ESP_COEX_PREFER_BT : ESP_COEX_PREFER_WIFI);
    }
}

float Controller::getTargetTemp() const {
    switch (mode) {
    case MODE_STEAM:
        // Dual boilers keep the brew boiler at brew temp while steaming.
        if (!systemInfo.capabilities.dualBoiler) {
            return settings.getTargetSteamTemp();
        }
        [[fallthrough]];
    case MODE_BREW:
    case MODE_GRIND: {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        Process *proc = currentProcess.get();
        if (proc != nullptr && proc->isActive() && proc->getType() == MODE_BREW) {
            auto brewProcess = static_cast<BrewProcess *>(proc);
            return brewProcess->getTemperature();
        }
        return profileManager->getSelectedProfile().temperature;
    }
    case MODE_WATER:
        return settings.getTargetWaterTemp();
    default:
        return 0;
    }
}

float Controller::getTargetSteamTemp() const {
    if (brewHeaterTestActive)
        return 0.0f;
    if (mode != MODE_STANDBY && (!systemInfo.capabilities.dualBoiler || isSteamHeaterActive())) {
        return settings.getTargetSteamTemp();
    }
    return 0.0f;
}

void Controller::setTargetTemp(float temperature) {
    pluginManager->trigger("boiler:targetTemperature:change", "value", temperature);
    switch (mode) {
    case MODE_BREW:
    case MODE_GRIND:
        profileManager->getSelectedProfile().temperature = temperature;
        break;
    case MODE_STEAM:
        settings.setTargetSteamTemp(static_cast<int>(temperature));
        break;
    case MODE_WATER:
        settings.setTargetWaterTemp(static_cast<int>(temperature));
        break;
    default:;
    }
    updateLastAction();
}

void Controller::setPressureScale(void) {
    if (systemInfo.capabilities.pressure) {
        comms.sendPressureScale(settings.getPressureScaling());
    }
}

void Controller::setMachineHardware() {
    if (!systemInfo.capabilities.dualBoiler || systemInfo.protocolMismatch)
        return;
    auto value = settings.getMachineHardware();
    if (hardwareSessionReady && !hardwareConfigurationError && appliedHardwareHash == machineHardwareHash(value))
        return;
    value.restart_if_required = true;
    comms.sendMachineHardware(value);
}

void Controller::setScaleFactors() {
    if (!systemInfo.capabilities.hwScale) {
        return;
    }

    const float scaleFactor1 = settings.getScaleFactor1();
    const float scaleFactor2 = settings.getScaleFactor2();

    if (!std::isfinite(scaleFactor1) || !std::isfinite(scaleFactor2) || std::abs(scaleFactor1) < 0.001f ||
        std::abs(scaleFactor2) < 0.001f) {
        ESP_LOGW(LOG_TAG, "Skipping invalid scale factors: %.3f, %.3f", scaleFactor1, scaleFactor2);
        return;
    }

    comms.sendScaleFactors(scaleFactor1, scaleFactor2, settings.getHardwareScaleSampleRateSps(),
                           settings.getHardwareScaleIdleAlpha(), settings.getHardwareScaleActiveAlpha());
}

void Controller::setPumpModelCoeffs(void) {
    if (systemInfo.capabilities.dimming) {
        // Default missing coeffs to NaN so a two-value "a,b" string keeps its
        // flow-measurement semantics (c,d NaN) on the controller side.
        float coeffs[4];
        parseFloatCsv(settings.getPumpModelCoeffs(), coeffs, 4, NAN);
        bool gearpumpEnabled = systemInfo.capabilities.hasAddon(7);
        // Slip is gear-pump only; send zeros otherwise so it stays a no-op.
        float slip[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        if (gearpumpEnabled) {
            parseFloatCsv(settings.getPumpSlipCoeffs(), slip, 4, 0.0f);
        }
        comms.sendPumpSettings(coeffs[0], coeffs[1], coeffs[2], coeffs[3],
                               gearpumpEnabled ? settings.getCommutationGain() : DEFAULT_COMMUTATION_GAIN,
                               gearpumpEnabled ? settings.getConvergenceGain() : DEFAULT_CONVERGENCE_GAIN,
                               gearpumpEnabled ? settings.getIntegralGain() : DEFAULT_INTEGRAL_GAIN, settings.getMaxPumpPower(),
                               slip[0], slip[1], slip[2], slip[3], gearpumpEnabled ? settings.getMinPumpPower() : 0.0f);
    }
}

void Controller::setHeaterSettings() {
    float pid[4];
    parseFloatCsv(settings.getPid(), pid, 4, 0.0f);
    float steamPid[3];
    parseFloatCsv(settings.getSteamPid(), steamPid, 3, 0.0f);
    float step[3];
    parseFloatCsv(settings.getBoilerStepResponse(), step, 3, 0.0f);
#ifdef GM_GROUP_WARMUP
    // Only a measured rate: the profile's step below errs slow for the rise check, which would size the boost too big.
    const float measuredRate = step[0] > 0.0f && step[1] > 0.0f && step[2] > 0.0f ? step[2] : 0.0f;
#endif
#ifdef GM_PROFILE_BOILER_STEP
    // No autotune has measured this boiler: the selected machine profile's step response, if it has one, so that the
    // heater-rise check need not wait its longest (fork/display/ProfileBoilerStep.h).
    if (!(step[0] > 0.0f && step[1] > 0.0f && step[2] > 0.0f)) {
        JsonDocument selection;
        ProfileBoilerStep::Step fallback{};
        if (!deserializeJson(selection, settings.getMachineProfileSelection()) &&
            ProfileBoilerStep::forProfile(selection["id"] | "", fallback)) {
            step[0] = fallback.delayS;
            step[1] = fallback.lagS;
            step[2] = fallback.rateCPerS;
        }
    }
#endif
#ifdef GM_GROUP_WARMUP
    groupWarmupRate = measuredRate;
    groupWarmupConfigured = false;
#endif
    comms.sendHeaterSettings(pid[0], pid[1], pid[2], pid[3], settings.isHeaterCoordinationEnabled(),
                             static_cast<uint32_t>(settings.getHeaterHandoverMs()), steamPid[0], steamPid[1], steamPid[2],
                             step[0], step[1], step[2]);
}

int Controller::getTargetGrindDuration() const { return settings.getTargetGrindDuration(); }

void Controller::setTargetGrindDuration(int duration) {
    Event event = pluginManager->trigger("controller:grindDuration:change", "value", duration);
    settings.setTargetGrindDuration(event.getInt("value"));
    updateLastAction();
}

void Controller::setTargetGrindVolume(double volume) {
    Event event = pluginManager->trigger("controller:grindVolume:change", "value", static_cast<float>(volume));
    settings.setTargetGrindVolume(event.getFloat("value"));
    updateLastAction();
}

void Controller::raiseTemp() {
    float temp = getTargetTemp();
    temp = constrain(temp + 1.0f, MIN_TEMP, MAX_TEMP);
    setTargetTemp(temp);
}

void Controller::lowerTemp() {
    float temp = getTargetTemp();
    temp = constrain(temp - 1.0f, MIN_TEMP, MAX_TEMP);
    setTargetTemp(temp);
}

void Controller::raiseSteamTemp() {
    float temp = getTargetSteamTemp();
    temp = constrain(temp + 1.0f, MIN_TEMP, MAX_TEMP);
    settings.setTargetSteamTemp(static_cast<int>(temp));
    pluginManager->trigger("boiler:targetSteamTemperature:change", "value", temp);
}

void Controller::lowerSteamTemp() {
    float temp = getTargetSteamTemp();
    temp = constrain(temp - 1.0f, MIN_TEMP, MAX_TEMP);
    settings.setTargetSteamTemp(static_cast<int>(temp));
    pluginManager->trigger("boiler:targetSteamTemperature:change", "value", temp);
}

void Controller::raiseBrewTarget() {
    if (isVolumetricAvailable() && profileManager->getSelectedProfile().isVolumetric()) {
        profileManager->getSelectedProfile().adjustVolumetricTarget(1);
    } else {
        profileManager->getSelectedProfile().adjustDuration(1);
    }
    handleProfileUpdate();
}

void Controller::lowerBrewTarget() {
    if (isVolumetricAvailable() && profileManager->getSelectedProfile().isVolumetric()) {
        profileManager->getSelectedProfile().adjustVolumetricTarget(-1);
    } else {
        profileManager->getSelectedProfile().adjustDuration(-1);
    }
    handleProfileUpdate();
}

void Controller::raiseGrindTarget() {
    if (settings.isVolumetricTarget() && isVolumetricAvailable()) {
        double newTarget = settings.getTargetGrindVolume() + 0.5;
        if (newTarget > BREW_MAX_VOLUMETRIC) {
            newTarget = BREW_MAX_VOLUMETRIC;
        }
        setTargetGrindVolume(newTarget);
    } else {
        int newDuration = getTargetGrindDuration() + 1000;
        if (newDuration > BREW_MAX_DURATION_MS) {
            newDuration = BREW_MAX_DURATION_MS;
        }
        setTargetGrindDuration(newDuration);
    }
}

void Controller::lowerGrindTarget() {
    if (settings.isVolumetricTarget() && isVolumetricAvailable()) {
        double newTarget = settings.getTargetGrindVolume() - 0.5;
        if (newTarget < BREW_MIN_VOLUMETRIC) {
            newTarget = BREW_MIN_VOLUMETRIC;
        }
        setTargetGrindVolume(newTarget);
    } else {
        int newDuration = getTargetGrindDuration() - 1000;
        if (newDuration < BREW_MIN_DURATION_MS) {
            newDuration = BREW_MIN_DURATION_MS;
        }
        setTargetGrindDuration(newDuration);
    }
}

#ifdef GM_GROUP_WARMUP
// Read from the UI, web and BLE tasks; updateControl() updates the model under the same lock.
bool Controller::isBrewHeldByGroupWarmup() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    // A cleaning program needs no warm group; activate() still refuses one through the group above the brew limit.
    return mode == MODE_BREW && !profileManager->getSelectedProfile().utility && groupWarmup.holdsBrew(millis());
}

Controller::GroupWarmupStatus Controller::getGroupWarmupStatus() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    return {static_cast<uint8_t>(groupWarmup.getPhase()), groupWarmup.boostSecondsLeft(millis()),
            static_cast<uint8_t>(groupWarmup.groupState()), groupWarmup.groupSecondsLeft(), groupWarmup.groupTempC()};
}

// A flush runs through the group in any mode, so it waits whatever the mode is (a request sent from Brew can land
// after a trip to Steam).
bool Controller::isFlushHeldByGroupWarmup() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    return groupWarmup.holdsFlush(millis());
}

float Controller::applyGroupWarmup(float shownTarget, float boilerTarget, bool active) {
    if (!groupWarmupConfigured) {
        // Set before the rate is read: a setHeaterSettings() on another task that stores a new rate clears it again.
        groupWarmupConfigured = true;
        JsonDocument selection;
        const char *profileId = deserializeJson(selection, settings.getMachineProfileSelection()) ? "" : selection["id"] | "";
        const group_warmup::ProfileGuess guess = group_warmup::profileGuess(profileId);
        groupWarmup.configure(settings.getGroupWarmupLearned().c_str(), groupWarmupRate, 0.0f, guess.factor, guess.rate);
    }
    // The offset actually applied at this target, which is less than the setting below 95 C with a scaled offset.
    groupWarmup.setGroupOffset(boilerTarget - shownTarget);
    // A grind draws no water: the warm-up goes on through it, so the shot after it still waits and asks.
    const bool idle = (mode == MODE_BREW || mode == MODE_GRIND) && !active;
    const float setpoint = groupWarmup.update(millis(), groupWarmupBoiler, currentHeaterPower / 100.0f, boilerTarget, idle,
                                              settings.isGroupWarmup());
    const group_warmup::Phase phase = groupWarmup.getPhase();
    if (phase != groupWarmupLogged) {
        groupWarmupLogged = phase;
        ESP_LOGI(LOG_TAG, "Group warm-up: phase %d, boiler %.1f C, target %.1f C, need %.3f s/K, warm %d, steady duty %.4f",
                 static_cast<int>(phase), groupWarmupBoiler, boilerTarget, groupWarmup.heatNeed(), groupWarmup.isWarm(),
                 groupWarmup.lastSteadyDuty());
    }
    if (groupWarmup.takeLearned()) {
        ESP_LOGI(LOG_TAG, "Group warm-up learned %.3f s/K, samples %s", groupWarmup.lastSample(), groupWarmup.learned().c_str());
        settings.setGroupWarmupLearned(String(groupWarmup.learned().c_str()));
    }
    return setpoint;
}

#endif
#ifdef GM_BREW_GUARD
bool Controller::isBrewOffTarget() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    return mode == MODE_BREW && brew_guard::offTarget(currentTemp, profileManager->getSelectedProfile().temperature);
}

Controller::CoolingState Controller::coolingStateLocked() const {
    if (cooling.isRunning())
        return CoolingState::Running;
    // A dual boiler's brew boiler has no way out but the group head.
    if (mode != MODE_BREW || isActiveLocked() || systemInfo.capabilities.dualBoiler)
        return CoolingState::NotOffered;
#ifdef GM_GROUP_WARMUP
    // The boost needs the boiler's heat for the group.
    const group_warmup::Phase phase = groupWarmup.getPhase();
    if (phase == group_warmup::Phase::Boost || phase == group_warmup::Phase::Coast)
        return CoolingState::NotOffered;
#endif
    if (!brew_guard::coolingUseful(currentTemp, profileManager->getSelectedProfile().temperature))
        return CoolingState::NotOffered;
    return isTankLow() ? CoolingState::TankLow : CoolingState::Possible;
}

Controller::BrewGuardStatus Controller::getBrewGuard() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    const unsigned long now = millis();
    brew_guard::Hold hold = brew_guard::Hold::None;
    const float target = profileManager->getSelectedProfile().temperature;
    const float limit = brew_guard::brewLimit(target);
    if (mode == MODE_BREW && brew_guard::tooHot(currentTemp, target))
        hold = brew_guard::Hold::TooHot;
#ifdef GM_GROUP_WARMUP
    // Over the boost and its coast the warm-up says when shots start again; after a trip to Steam the heat is steam's.
    const group_warmup::Phase phase = groupWarmup.getPhase();
    if (isBrewHeldByGroupWarmup() &&
        (hold == brew_guard::Hold::None || phase == group_warmup::Phase::Boost || phase == group_warmup::Phase::Coast))
        hold = brew_guard::Hold::WarmUp;
#endif
    BrewGuardStatus status{};
    status.hold = static_cast<uint8_t>(hold);
    status.limit = limit;
    status.secondsToLimit = hold == brew_guard::Hold::TooHot ? boilerFall.secondsToAlone(limit) : 0;
    status.offTarget = isBrewOffTarget() && settings.getWarnTemperature() != WARNING_LEVEL_IGNORE;
    status.cooling = coolingStateLocked();
    status.coolingSecondsLeft = cooling.secondsLeft(now);
    status.coolingResult = static_cast<uint8_t>(cooling.lastResult(now));
    status.coolingGoal = cooling.goalTemp();
    return status;
}

// Not from Steam: on the way to Brew the pump fills the boiler first.
bool Controller::canCoolToColdLocked() const {
    return mode != MODE_STEAM && !isActiveLocked() && !systemInfo.capabilities.dualBoiler && !isTankLow() &&
           currentTemp > brew_guard::COLD_C;
}

void Controller::startCooling(bool toCold) {
    if (!loaded || !comms.isConnected() || !isReady())
        return;
    bool leftOtherMode = false;
    if (toCold) {
        {
            std::lock_guard<std::recursive_mutex> guard(processMutex);
            if (!canCoolToColdLocked())
                return;
        }
        if (mode != MODE_BREW) {
            setMode(MODE_BREW); // not under the lock: it calls the plugins
            leftOtherMode = true;
        }
    }
    if (!startCoolingProcess(toCold)) {
        // Refused in between: Brew would heat the boiler. Another process that started meanwhile keeps its mode.
        if (leftOtherMode) {
            {
                std::lock_guard<std::recursive_mutex> guard(processMutex);
                if (!isActiveLocked())
                    standbyAfterCooling = true;
            }
            selectStandbyAfterCooling();
        }
        return;
    }
    ESP_LOGI(LOG_TAG, "Cooling the boiler from %.1f C through the steam wand", currentTemp);
}

// Brew would heat the boiler again. A mode picked meanwhile stays. The flag falls last: until then startProcessLocked()
// refuses, so that no flush runs on into Standby.
void Controller::selectStandbyAfterCooling() {
    if (!standbyAfterCooling)
        return;
    if (mode == MODE_BREW)
        setMode(MODE_STANDBY);
    standbyAfterCooling = false;
}

bool Controller::startCoolingProcess(bool toCold) {
    auto process = std::make_unique<BrewProcess>(COOLING_PROFILE, ProcessTarget::TIME);
    std::vector<const char *> events;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        if (mode != MODE_BREW || !(toCold ? canCoolToColdLocked() : coolingStateLocked() == CoolingState::Possible))
            return false;
        clearLocked(events);
        startProcessLocked(std::move(process), events);
        if (currentProcess == nullptr)
            return false; // an update or an error came in between
        cooling.start(millis(), currentTemp, profileManager->getSelectedProfile().temperature, toCold);
        standbyAfterCooling = toCold;
        events.push_back("controller:brew:start");
    }
    updateControl(); // same immediate send as startProcess()
    dispatchEvents(events);
    return true;
}

// True when the running cooling has to end. Every other way it can end goes through deactivateLocked().
bool Controller::updateCoolingLocked() {
    const unsigned long now = millis();
    if (!cooling.isRunning()) {
        if (currentHeaterPower > brew_guard::FallEstimate::HEATING_PERCENT)
            boilerFall.reset();
        else
            boilerFall.add(now, currentTemp);
        return false;
    }
    boilerFall.reset();
    if (mode != MODE_BREW)
        return true; // another mode heats to its own temperature
    const brew_guard::Result result = cooling.update(now, currentTemp, isTankLow());
    if (result == brew_guard::Result::None)
        return false;
    ESP_LOGI(LOG_TAG, "Cooling ended at %.1f C, result %d", currentTemp, static_cast<int>(result));
    return true;
}

void Controller::rememberBrewAsk() {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    brewAsked = true;
    brewAskedAt = millis();
    brewAskedProfile = profileManager->getSelectedProfile().id;
}

// The brew switch pressed again after a question about the same profile is its answer. A machine without a screen has no
// other way to give it.
bool Controller::takeBrewAsk() {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    const bool answers = brewAsked && millis() - brewAskedAt < brew_guard::ASK_OPEN_MS &&
                         brewAskedProfile == profileManager->getSelectedProfile().id;
    brewAsked = false;
    return answers;
}

#endif
void Controller::updateControl() {
    // Never drive a controller whose protocol version we don't match -- the
    // commands could be misinterpreted (OTA recovery still works; see onSystemInfo).
    if (systemInfo.protocolMismatch) {
        return;
    }

    // Hold the process lock across the deref: deactivate()/clear() on other tasks
    // can delete the process mid-computation (GM-147). comms sends are queued
    // (pumped from comms.loop()), so no cross-task blocking happens under the lock.
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    Process *proc = currentProcess.get();
    bool active = isActiveLocked();

    float targetTemp = getTargetTemp();
#ifdef GM_GROUP_WARMUP
    const float shownTarget = targetTemp;
#endif
    if (targetTemp > .0f) {
#ifdef GM_SCALED_TEMP_OFFSET
        targetTemp = ScaledTempOffset::toBoiler(targetTemp, static_cast<float>(settings.getTemperatureOffset()));
#else
        targetTemp = targetTemp + static_cast<float>(settings.getTemperatureOffset());
#endif
    }
#ifdef GM_GROUP_WARMUP
    targetTemp = applyGroupWarmup(shownTarget, targetTemp, active && !(proc != nullptr && proc->getType() == MODE_GRIND));
#endif

    bool altRelayActive = false;
    if (active && proc->isAltRelayActive()) {
        if (proc->getType() == MODE_GRIND && settings.getAltRelayFunction() == ALT_RELAY_GRIND) {
            altRelayActive = true;
        }
    }

    // Build the per-component commands, then deliver boiler + pump + valve + alt
    // together in a single batched frame so the controller applies them as one
    // atomic update.
    BoilerCommand boiler;
    boiler.index = 0;
    boiler.setpoint = targetTemp;
    PumpCommand pump;
    pump.index = 0;
    RelayCommand relay; // index 0 = brew valve
    relay.index = 0;

    bool handled = false;
#ifdef GM_STEAM_REFILL
    if (!active || proc->getType() != MODE_STEAM)
        steamRefill.reset(); // the next steaming starts from the pressure it finds
#endif
    if (active && systemInfo.capabilities.pressure) {
        if (proc->getType() == MODE_STEAM) {
            targetPressure = settings.getSteamPumpCutoff();
            targetFlow = proc->getPumpValue() * 0.1f;
#ifdef GM_STEAM_REFILL
            // While the wand is open the pump puts back what leaves as steam (#86)
            const steam_refill::Pump refill = steamRefill.update({pressure, currentTemp, currentHeaterPower, currentPumpFlow},
                                                                 {getTargetTemp(), targetPressure, targetFlow}, millis());
            targetPressure = refill.limitBar;
            targetFlow = refill.flowMlPerS;
#endif
            relay.open = false;
            pump.mode = PumpControlMode::Flow; // flow target, pressure as the limit
            pump.flow = targetFlow;
            pump.pressure = targetPressure;
            handled = true;
        } else if (proc->getType() == MODE_BREW) {
            auto *brewProcess = static_cast<BrewProcess *>(proc);
            if (brewProcess->isAdvancedPump()) {
                const bool pressureTarget = brewProcess->getPumpTarget() == PumpTarget::PUMP_TARGET_PRESSURE;
                relay.open = brewProcess->isRelayActive();
                pump.mode = pressureTarget ? PumpControlMode::Pressure : PumpControlMode::Flow;
                // Mushroom-valve machines lose the cracking pressure before the puck; command the sensor-side value
                pump.pressure = brewProcess->getPumpPressure();
                if (pump.pressure > 0.0f) {
                    pump.pressure += settings.getPressureOffset();
                }
                pump.flow = brewProcess->getPumpFlow();
#ifdef GM_BREW_GUARD
                if (cooling.isRunning())
                    pump.flow = cooling.flowLimit(currentTemp);
#endif
#ifdef GM_PUMP_DUTY
                if (longPumpRun(proc) && (pressureTarget || pump.flow > 0.0f)) { // a flow target of 0 is no flow, not no limit
                    float coeffs[4];
                    parseFloatCsv(settings.getPumpModelCoeffs(), coeffs, 4, NAN);
                    // The phase's own pressure, not the one of its transition: a changed limit is a message to the controller.
                    pump.flow = pump_duty::cappedFlow(pump.flow, coeffs, brewProcess->currentPhase.pumpAdvanced.pressure);
                }
#endif
                targetPressure = brewProcess->getPumpPressure();
                targetFlow = pump.flow;
                handled = true;
            }
        }
    }
#ifdef GM_STEAM_REFILL
    if (const char *line = steamLog.update({pressure, currentTemp, currentHeaterPower, currentPumpFlow}, mode == MODE_STEAM,
                                           steamRefill.isOpen(), millis()))
        ESP_LOGI(LOG_TAG, "%s", line);
#endif

    // Only send components that changed since the last update. The controller is
    // stateful and every message is acknowledged, so re-sending unchanged values
    // each cycle is unnecessary; a periodic ping (see loop()) keeps the watchdog
    // fed when nothing changes. controlStateSent is cleared to force a full resend.
    auto &batch = controlBatch;
    size_t count = 0;
    const bool full = !controlStateSent.exchange(true); // claim the flag first so a concurrent reset is never lost
    if (full || boiler != lastBoiler)
        batch[count++] = comms.buildBoilerControl(boiler.index, boiler.mode, boiler.setpoint);

    if (systemInfo.capabilities.dualBoiler) {
        float targetSteamTemp = getTargetSteamTemp();
        BoilerCommand boiler2;
        boiler2.index = 1;
        boiler2.setpoint = targetSteamTemp;
        RelayCommand refill; // index 2 = refill valve
        refill.index = 2;
        RelayCommand water; // index 3 = steam-pressure hot-water valve
        water.index = 3;

        // On dual-boiler machines, steam pressure supplies the hot water. Opening
        // the dedicated valve must not start the brew pump or create a PumpProcess.
        water.open = waterValveActive;

        const int steamRefillMode = settings.getSteamRefillMode();
        const bool steamLevelEnabled = settings.getSteamLevelEnabled();
        const uint32_t steamRefillPostClearMs = settings.getSteamRefillPostClearSeconds() * 1000u;
        if (steamRefillPostClear && millis() - steamRefillClearedAt >= steamRefillPostClearMs)
            steamRefillPostClear = false;
        if (steamRefillMode == 2) {
            refill.open = mode != MODE_STANDBY && steamLevelEnabled && isSteamRefillTankLevelOK() &&
                          (steamBoilerLow || steamRefillPostClear);
        } else if (steamRefillMode == 1 && steamLevelEnabled && !active && mode != MODE_STANDBY &&
                   (steamBoilerLow || steamRefillPostClear) && isSteamRefillTankLevelOK()) {
            targetPressure = 0.0f;
            targetFlow = 0.0f;
            relay.open = false;
            pump.mode = PumpControlMode::Power;
            pump.power = 100;
            refill.open = true;
            handled = true;
        }

        if (full || boiler2 != lastBoiler2)
            batch[count++] = comms.buildBoilerControl(boiler2.index, boiler2.mode, boiler2.setpoint);
        if (full || refill != lastRefill)
            batch[count++] = comms.buildRelayControl(refill.index, refill.open); // index 2 = refill relay
        if (full || water != lastWater)
            batch[count++] = comms.buildRelayControl(water.index, water.open); // index 3 = hot-water valve
        lastBoiler2 = boiler2;
        lastRefill = refill;
        lastWater = water;
    }

    if (!handled) {
        targetPressure = 0.0f;
        targetFlow = 0.0f;
        relay.open = active && proc->isRelayActive();
        pump.mode = PumpControlMode::Power;
        pump.power = active ? proc->getPumpValue() : 0;
#ifdef GM_PUMP_DUTY
        if (active && longPumpRun(proc))
            pump.power = pump_duty::cappedPower(pump.power);
#endif
    }

    if (full || pump != lastPump)
        batch[count++] = comms.buildPumpControl(pump.index, pump.mode, pump.power, pump.pressure, pump.flow);
    if (full || relay != lastRelay)
        batch[count++] = comms.buildRelayControl(relay.index, relay.open); // index 0 = brew valve
    if (full || altRelayActive != lastAlt)
        batch[count++] = comms.buildRelayControl(1, altRelayActive); // index 1 = alt relay

    if (count > 0)
        comms.sendBatch(batch, count);

    lastBoiler = boiler;
    lastPump = pump;
    lastRelay = relay;
    lastAlt = altRelayActive;
}

void Controller::activate(bool ignoreWarnings) {
    // Never create a process while startup is incomplete or the controller is
    // absent. The UI can be reached by tapping through the startup screen, and
    // previously its Start action ran against a half-initialized BLE session.
#ifdef GM_DRINKS
    // Boiler Fill's run held after a drink's steam: it goes first, and the brew follows it.
    if (mode == MODE_BREW && loaded && comms.isConnected() && isReady() && DrinksPlugin::instance().fillBeforeBrew(isActive()))
        return;
#endif
    if (isActive() || !loaded || !comms.isConnected() || !isReady())
        return;
#ifdef GM_DRINKS
    if (drinkGrindsNow()) {
#ifdef GM_BREW_GUARD
        // The shot's own checks come ahead of its grind, so that no coffee is ground for a shot that is held or would
        // ask; the answer then covers the brew of that coffee.
        const BrewGuardStatus guardNow = getBrewGuard();
        if (guardNow.hold != 0)
            return;
        if (!ignoreWarnings && (guardNow.offTarget || warnings.hasError())) {
            rememberBrewAsk();
            pluginManager->trigger("controller:brew:confirm");
            return;
        }
        drinkGroundAnswered = ignoreWarnings;
#endif
        activateGrind();
        drinkGround = isGrindActive(); // a grind that did not start leaves the next press to grind
        return;
    }
#ifdef GM_BREW_GUARD
    if (drinkGround && drinkGroundAnswered)
        ignoreWarnings = true;
#endif
#endif
    if (mode == MODE_BREW && profileManager->getSelectedProfile().phases.empty()) {
        ESP_LOGW(LOG_TAG, "Brew requested but profile id %s has no phases", profileManager->getSelectedProfile().id.c_str());
        return;
    }
#ifdef GM_GROUP_WARMUP
    if (isBrewHeldByGroupWarmup()) {
        ESP_LOGI(LOG_TAG, "Brew held: the boost warm-up has the boiler above brew temperature");
        return;
    }
#endif
    // An error-level warning turns the start into a confirmation request; the UIs answer with activate(true).
    bool ask = warnings.hasError();
#ifdef GM_BREW_GUARD
    if (mode == MODE_BREW) {
        const Profile &profile = profileManager->getSelectedProfile();
        const bool group = drawsThroughGroup(profile);
        if (group && brew_guard::tooHot(currentTemp, profile.temperature)) {
            ESP_LOGI(LOG_TAG, "Brew held: the boiler is at %.1f C, above %.0f C", currentTemp,
                     brew_guard::brewLimit(profile.temperature));
            return;
        }
        if (group && !profile.utility && isBrewOffTarget() && settings.getWarnTemperature() != WARNING_LEVEL_IGNORE)
            ask = true;
    }
#endif
    if (mode == MODE_BREW && !ignoreWarnings && ask) {
#ifdef GM_BREW_GUARD
        rememberBrewAsk();
#endif
        pluginManager->trigger("controller:brew:confirm");
        return;
    }
    clear();
    comms.tare();
    currentWaterPumped = 0.0f;
    if (isVolumetricAvailable()) {
        const auto source = getActiveScaleSource();
        {
            std::lock_guard<std::recursive_mutex> guard(processMutex);
            currentVolumetricSource = source;
        }
        if (mode == MODE_BREW) {
            pluginManager->trigger("controller:brew:prestart");
            delay(200);
        }
    }
    switch (mode) {
    case MODE_BREW:
#ifdef GM_DRINKS
        drinkGround = false; // the next cup grinds again
#endif
        startProcess(new BrewProcess(profileManager->getSelectedProfile(),
                                     profileManager->getSelectedProfile().isVolumetric() && isVolumetricAvailable()
                                         ? ProcessTarget::VOLUMETRIC
                                         : ProcessTarget::TIME,
                                     settings.getBrewDelay()));
        break;
    case MODE_STEAM:
        startProcess(new SteamProcess(STEAM_SAFETY_DURATION_MS, settings.getSteamPumpPercentage()));
        break;
    case MODE_WATER:
        startProcess(new PumpProcess());
        break;
    default:;
    }
    bool brewStarted;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        brewStarted = currentProcess != nullptr && currentProcess->getType() == MODE_BREW;
    }
    if (brewStarted) {
        pluginManager->trigger("controller:brew:start");
    }
}

// A UI declined the brew confirmation; every UI showing it dismisses.
void Controller::cancelBrewConfirm() {
#ifdef GM_BREW_GUARD
    takeBrewAsk(); // the question is answered: the next press asks again
#endif
    pluginManager->trigger("controller:brew:confirm:cancel");
}

void Controller::deactivate() {
    std::vector<const char *> events;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        deactivateLocked(events);
    }
    if (!events.empty())
        afterDeactivate();
    dispatchEvents(events);
}

// Runs for every ended process, stopped by hand or finished on its own: stop command, tare, then relax once they are ACKed.
void Controller::afterDeactivate() {
#ifdef GM_BREW_GUARD
    selectStandbyAfterCooling(); // before the next command
#endif
    updateControl();
    bool shot;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        shot = lastProcess != nullptr && lastProcess->getType() == MODE_BREW &&
               !static_cast<BrewProcess *>(lastProcess.get())->isUtility();
    }
    if (!shot)
        comms.tare(); // shots tare on history:shot:recorded, once their final weight is taken
    relaxPending = true;
    relaxRequestedAt = millis();
}

void Controller::deactivateLocked(std::vector<const char *> &events) {
    if (currentProcess == nullptr) {
        return;
    }
    lastProcess = std::move(currentProcess);
#ifdef GM_BREW_GUARD
    cooling.stopped(millis()); // no effect once it has ended by itself, or for another process
#endif
    bool utility = false;
    // A process that was stopped by hand or ran out on time never stamped its own end; status reads elapsed time from it.
    if (lastProcess->getType() == MODE_BREW) {
        auto *brew = static_cast<BrewProcess *>(lastProcess.get());
        if (brew->finished == 0)
            brew->finished = millis();
        utility = brew->isUtility();
        if (!utility)
            flushPending = true; // a shot leaves grounds behind, a flush does not
        events.push_back("controller:brew:end");
    } else if (lastProcess->getType() == MODE_GRIND) {
        auto *grind = static_cast<GrindProcess *>(lastProcess.get());
        if (grind->finished == 0)
            grind->finished = millis();
        events.push_back("controller:grind:end");
    }
    events.push_back("controller:process:end");
    updateLastAction();
    if (utility)
        clearLocked(events); // a flush has nothing to show, skip the finished screen
}

void Controller::clear() {
    std::vector<const char *> events;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        clearLocked(events);
    }
    dispatchEvents(events);
}

void Controller::clearLocked(std::vector<const char *> &events) {
    processCompleted = true;
    if (lastProcess != nullptr && lastProcess->getType() == MODE_BREW) {
        events.push_back("controller:brew:clear");
    }
    lastProcess.reset();
    currentVolumetricSource = VolumetricMeasurementSource::INACTIVE;
#ifdef NIGHTLY_BUILD
    latestFlowEstimation = 0.0;
    estimatorAtLastPhysicalMeasurement = 0.0;
    lastPhysicalMeasurement = 0.0;
    flowEstimationOffset = 0.0;
    flowEstimationValid = false;
    physicalMeasurementValid = false;
    physicalEstimatorBaselineValid = false;
#endif
}

void Controller::activateGrind() {
    pluginManager->trigger("controller:grind:start");
    if (isGrindActive())
        return;
    clear();
    const auto grindScaleSource = getGrindScaleSource();
    if (settings.isVolumetricTarget() && grindScaleSource != VolumetricMeasurementSource::INACTIVE) {
        {
            std::lock_guard<std::recursive_mutex> guard(processMutex);
            currentVolumetricSource = grindScaleSource;
        }
        startProcess(new GrindProcess(ProcessTarget::VOLUMETRIC, 0, settings.getTargetGrindVolume(), settings.getGrindDelay()));
    } else {
        startProcess(
            new GrindProcess(ProcessTarget::TIME, settings.getTargetGrindDuration(), settings.getTargetGrindVolume(), 0.0));
    }
}

void Controller::deactivateGrind() {
    deactivate();
    clear();
}

void Controller::activateStandby() {
    setMode(MODE_STANDBY);
    deactivate();
}

void Controller::deactivateStandby() {
    deactivate();
    setMode(MODE_BREW);
}

bool Controller::isActive() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    return isActiveLocked();
}

bool Controller::isGrindActive() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    return currentProcess != nullptr && currentProcess->isActive() && currentProcess->getType() == MODE_GRIND;
}

bool Controller::isBrewActive() const {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    return currentProcess != nullptr && currentProcess->isActive() && currentProcess->getType() == MODE_BREW;
}

int Controller::getMode() const { return mode; }

// A mode the module chooses on its own (the startup mode, the auto-wakeup's Brew). A plugin may take it over, to apply it
// later: it stops the event's propagation.
void Controller::setAutomaticMode(int newMode) {
    if (!pluginManager->trigger("controller:mode:automatic", "value", newMode).stopPropagation)
        setMode(newMode);
}

void Controller::setMode(int newMode) {
    if (systemInfo.capabilities.dualBoiler && (newMode == MODE_STEAM || newMode == MODE_WATER))
        newMode = MODE_BREW;
#ifdef GM_AUTOTUNE_REST
    dropWaitingAutotune(); // a controller error and a link loss come through here too, on their way to Standby
#endif
    if (newMode == MODE_STANDBY) {
        waterValveActive = false;
        waterButtonPressed = false;
    }
    Event modeEvent = pluginManager->trigger("controller:mode:change", "value", newMode);
    const int previousMode = mode;
    mode = modeEvent.getInt("value");
    if (systemInfo.capabilities.dualBoiler) {
        if (mode == MODE_STANDBY) {
            if (previousMode != MODE_STANDBY && settings.getDefaultSteamMode() == 2)
                settings.setPersistentSteamState(steamHeaterActive);
            steamHeaterActive = false;
        } else if (previousMode == MODE_STANDBY && mode == MODE_BREW) {
            const int steamMode = settings.getDefaultSteamMode();
            steamHeaterActive = steamMode == 1 || (steamMode == 2 && settings.getPersistentSteamState());
        }
    }
    if (mode == MODE_BREW && previousMode != MODE_BREW)
        flushPending = true; // entering brew mode, including wake-up from standby
#ifdef GM_DRINKS
    if (mode != MODE_BREW)
        drinkGround = false; // after steam or standby the coffee is ground afresh
#endif
    steamReady = false;
#ifdef GM_BREW_GUARD
    takeBrewAsk(); // a question from before the change is no longer open
#endif

    updateLastAction();
    setTargetTemp(getTargetTemp());
    setHeaterSettings();
}

void Controller::onTempRead(float temperature) {
#ifdef GM_SCALED_TEMP_OFFSET
    float temp = ScaledTempOffset::toShown(temperature, static_cast<float>(settings.getTemperatureOffset()));
#else
    float temp = temperature - static_cast<float>(settings.getTemperatureOffset());
#endif
    Event event = pluginManager->trigger("boiler:currentTemperature:change", "value", temp);
    currentTemp = event.getFloat("value");
}

void Controller::onPressureRead(float pressure) {
    float p = pressure;
    // Only a running brew opens the grouphead valve, so only then does the mushroom valve eat its cracking pressure
    if (isBrewActive())
        p = std::max(0.0f, p - settings.getPressureOffset());
    Event event = pluginManager->trigger("boiler:pressure:change", "value", p);
    this->pressure = event.getFloat("value");
}

void Controller::updateLastAction() { lastAction = millis(); }

void Controller::onOTAUpdate() {
    activateStandby();
    updating = true;
}

void Controller::onProfileSave() const { profileManager->saveProfile(profileManager->getSelectedProfile()); }

void Controller::onProfileSaveAsNew() {
    Profile &profile = profileManager->getSelectedProfile();
    profile.label = "Copy of " + profileManager->getSelectedProfile().label;
    profile.id = generateShortID();
    settings.setSelectedProfile(profile.id);
    profileManager->saveProfile(profileManager->getSelectedProfile());
    profileManager->addFavoritedProfile(profile.id);
}

void Controller::onVolumetricMeasurement(double measurement, VolumetricMeasurementSource source) {
#ifndef NIGHTLY_BUILD
    if (source == VolumetricMeasurementSource::FLOW_ESTIMATION) {
        return;
    }
#endif

    if (source == VolumetricMeasurementSource::BLUETOOTH) {
        lastBluetoothMeasurement.store(millis());
    } else if (source == VolumetricMeasurementSource::HARDWARE) {
        lastHardwareMeasurement.store(millis());
    }

    double effectiveMeasurement = measurement;
#ifdef NIGHTLY_BUILD
    bool switchedToFlowEstimation = false;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        const bool physicalSourceSelected = currentVolumetricSource == VolumetricMeasurementSource::HARDWARE ||
                                            currentVolumetricSource == VolumetricMeasurementSource::BLUETOOTH;
        const bool activeBrew = currentProcess != nullptr && currentProcess->getType() == MODE_BREW && currentProcess->isActive();

        if (source == VolumetricMeasurementSource::FLOW_ESTIMATION) {
            latestFlowEstimation = measurement;
            flowEstimationValid = true;

            if (activeBrew && physicalSourceSelected && !isScaleSourceHealthy(currentVolumetricSource)) {
                // Continue from the last physical weight, including the virtual
                // weight accumulated during the physical source's timeout.
                flowEstimationOffset =
                    physicalMeasurementValid
                        ? lastPhysicalMeasurement -
                              (physicalEstimatorBaselineValid ? estimatorAtLastPhysicalMeasurement : measurement)
                        : 0.0;
                currentVolumetricSource = VolumetricMeasurementSource::FLOW_ESTIMATION;
                switchedToFlowEstimation = true;
            }

            if (currentVolumetricSource == VolumetricMeasurementSource::FLOW_ESTIMATION) {
                effectiveMeasurement = measurement + flowEstimationOffset;
            }
        } else if (physicalSourceSelected && source == currentVolumetricSource) {
            lastPhysicalMeasurement = measurement;
            physicalMeasurementValid = true;
            if (flowEstimationValid) {
                estimatorAtLastPhysicalMeasurement = latestFlowEstimation;
                physicalEstimatorBaselineValid = true;
            }
        }
    }

    if (switchedToFlowEstimation) {
        ESP_LOGW(LOG_TAG, "Selected physical scale stopped reporting; continuing shot with flow estimation (offset %.3f g)",
                 flowEstimationOffset);
    }
#endif

    if (source == VolumetricMeasurementSource::FLOW_ESTIMATION) {
        pluginManager->trigger(F("controller:volumetric-measurement:estimation:change"), "value",
                               static_cast<float>(measurement));
    } else if (source == VolumetricMeasurementSource::HARDWARE) {
        pluginManager->trigger(F("controller:volumetric-measurement:hardware:change"), "value", static_cast<float>(measurement));
    } else {
        pluginManager->trigger(F("controller:volumetric-measurement:bluetooth:change"), "value", static_cast<float>(measurement));
    }

    // Keep the unified stream on the source selected when the process started.
    // Live health-based selection is only used while no process source is
    // locked. This keeps shot history, the UI, and process volume in agreement
    // if another scale remains healthy after the selected scale stops reporting.
    if (source == getEffectiveScaleSource()) {
        pluginManager->trigger(F("controller:volumetric-measurement:active:change"), "value",
                               normalizeWeightForDisplay(effectiveMeasurement));
    }

    // This callback fires from the NimBLE task on core 0; deactivate()/clear() on
    // other tasks can delete the processes, so hold the lock across the deref (GM-147).
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    if (currentVolumetricSource != source) {
        ESP_LOGD(LOG_TAG, "Ignoring volumetric measurement, source does not match");
        return;
    }
    if (currentProcess != nullptr) {
        currentProcess->updateVolume(effectiveMeasurement);
    }
    if (lastProcess != nullptr && !lastProcess->isComplete()) {
        lastProcess->updateVolume(effectiveMeasurement);
    }
}

VolumetricMeasurementSource Controller::getPreferredScaleSource() const {
    const String preferred = settings.getPreferredScaleSource();
    if (preferred == "hardware") {
        return VolumetricMeasurementSource::HARDWARE;
    }
    if (preferred == "bluetooth") {
        return VolumetricMeasurementSource::BLUETOOTH;
    }
    return VolumetricMeasurementSource::FLOW_ESTIMATION;
}

VolumetricMeasurementSource Controller::getActiveScaleSource() const {
    // Always use BT scale for grinding
    if (mode == MODE_GRIND) {
        return getGrindScaleSource();
    }

    const auto preferred = getPreferredScaleSource();

    if (preferred == VolumetricMeasurementSource::HARDWARE && isHardwareScaleHealthy()) {
        return VolumetricMeasurementSource::HARDWARE;
    }
    if (preferred == VolumetricMeasurementSource::BLUETOOTH && isBluetoothScaleHealthy()) {
        return VolumetricMeasurementSource::BLUETOOTH;
    }
    // Auto prefers a paired BLE scale: the user connected it on purpose (GM-249).
    if (isBluetoothScaleHealthy()) {
        return VolumetricMeasurementSource::BLUETOOTH;
    }
    if (isHardwareScaleHealthy()) {
        return VolumetricMeasurementSource::HARDWARE;
    }

#ifdef NIGHTLY_BUILD
    return VolumetricMeasurementSource::FLOW_ESTIMATION;
#else
    return VolumetricMeasurementSource::INACTIVE;
#endif
}

VolumetricMeasurementSource Controller::getEffectiveScaleSource() const {
    VolumetricMeasurementSource processSource;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        processSource = currentVolumetricSource;
    }
    return processSource != VolumetricMeasurementSource::INACTIVE ? processSource : getActiveScaleSource();
}

VolumetricMeasurementSource Controller::getGrindScaleSource() const {
#ifdef GM_SIM_SCALE // the demo weighs the grind on its simulated scale
    if (isHardwareScaleHealthy())
        return VolumetricMeasurementSource::HARDWARE;
#endif
    return isBluetoothScaleHealthy() ? VolumetricMeasurementSource::BLUETOOTH : VolumetricMeasurementSource::INACTIVE;
}

bool Controller::isScaleSourceHealthy(VolumetricMeasurementSource source) const {
    if (source == VolumetricMeasurementSource::HARDWARE) {
        return isHardwareScaleHealthy();
    }
    if (source == VolumetricMeasurementSource::BLUETOOTH) {
        return isBluetoothScaleHealthy();
    }
    return false;
}

String Controller::getActiveScaleSourceName() const {
    const auto source = getEffectiveScaleSource();
    if (source == VolumetricMeasurementSource::HARDWARE) {
        return "hardware";
    }
    if (source == VolumetricMeasurementSource::BLUETOOTH) {
        return "bluetooth";
    }
    if (source == VolumetricMeasurementSource::FLOW_ESTIMATION) {
        return "estimation";
    }
    return "inactive";
}

bool Controller::isBluetoothScaleHealthy() const {
    const unsigned long lastMeasurement = lastBluetoothMeasurement.load();
    return lastMeasurement != 0 && millis() - lastMeasurement < BLUETOOTH_GRACE_PERIOD_MS;
}

bool Controller::isHardwareScaleHealthy() const {
    if (!systemInfo.capabilities.hwScale) {
        return false;
    }
    const unsigned long lastMeasurement = lastHardwareMeasurement.load();
    return lastMeasurement != 0 && millis() - lastMeasurement < HARDWARE_GRACE_PERIOD_MS;
}

void Controller::onFlush() {
    if (!isMachineHardwareReady())
        return;
#ifdef GM_GROUP_WARMUP
    if (isFlushHeldByGroupWarmup()) {
        ESP_LOGI(LOG_TAG, "Flush held: the boost warm-up has the boiler above brew temperature");
        return;
    }
#endif
    // Allocate outside the lock; reachable from the UI, AsyncTCP and BLE tasks (GM-147).
    const int duration = settings.getFlushDuration();
    Profile profile = FLUSH_PROFILE;
    profile.temperature = profileManager->getSelectedProfile().temperature;
    profile.phases[0].duration = duration > 0 ? duration : FLUSH_HOLD_MAX_DURATION_S; // 0 = hold, capped
    auto flush = std::make_unique<BrewProcess>(profile, ProcessTarget::TIME, settings.getBrewDelay());
    flush->holdPhase = duration == 0; // pump phase ends on onFlushRelease(), the drain phase still runs
    std::vector<const char *> events;
    {
        std::lock_guard<std::recursive_mutex> guard(processMutex);
        if (isActiveLocked()) {
            return;
        }
        clearLocked(events);
        startProcessLocked(std::move(flush), events);
        if (currentProcess != nullptr) { // null: refused
            flushPending = false;
            events.push_back("controller:brew:start");
        }
    }
    updateControl(); // same immediate send as startProcess()
    dispatchEvents(events);
}

// Every hold-to-flush source (physical button, touch, web) funnels its release through here.
void Controller::onFlushRelease() {
    std::lock_guard<std::recursive_mutex> guard(processMutex);
    if (currentProcess != nullptr && currentProcess->getType() == MODE_BREW) {
        static_cast<BrewProcess *>(currentProcess.get())->release();
    }
}

void Controller::onVolumetricDelete() {
    if (profileManager->getSelectedProfile().isVolumetric()) {
        profileManager->getSelectedProfile().removeVolumetricTarget();
    }
}

// A long press on a momentary button that starts a shot (brew or a profile) flushes instead.
static bool longPressFlushes(const String &behavior) {
    return behavior != "" && behavior != "none" && behavior != "steam" && behavior != "water" && behavior != "flush";
}

ButtonHandler::Config Controller::buttonConfig() const {
    ButtonHandler::Config cfg;
    cfg.momentary = settings.isMomentaryButtons();
    const bool holdFlush = settings.getFlushDuration() == 0;
    for (uint8_t i = 0; i < ButtonHandler::BUTTON_COUNT; i++) {
        const String behavior = settings.getButtonBehavior(i);
        cfg.longPress[i] = cfg.momentary && longPressFlushes(behavior);
        cfg.clickOnPress[i] = holdFlush && behavior == "flush"; // a hold-to-flush has to start on press
    }
    // Only pay the combo window when the virtual third button does something
    const String third = settings.getButtonBehavior(ButtonHandler::COMBO_BUTTON);
    cfg.combo = third != "" && third != "none";
    return cfg;
}

void Controller::onButtonEvent(uint8_t index, ButtonHandler::Event event) {
    using Event = ButtonHandler::Event;
    const String behavior = settings.getButtonBehavior(index);
    ESP_LOGV(LOG_TAG, "Button %d event %d, behavior: %s", index, static_cast<int>(event), behavior.c_str());
    switch (event) {
    case Event::PRESS:
    case Event::CLICK:
        runButtonBehavior(behavior, true);
        break;
    case Event::RELEASE:
        runButtonBehavior(behavior, false);
        break;
    case Event::LONG_PRESS:
        handleFlushButton(true);
        break;
    case Event::LONG_PRESS_END:
        handleFlushButton(false);
        break;
    case Event::CLICK_END:
        if (behavior == "flush")
            onFlushRelease();
        else if (behavior == "water" && systemInfo.capabilities.dualBoiler)
            handleWaterButton(false);
        break;
#ifdef GM_SWITCH_RESYNC
    case Event::FOUND_ON: // no action until the switch has been off and on again; only the "steam switch on" warning follows
        ESP_LOGI(LOG_TAG, "Button %d (%s) was on when the controller link came up: no action until it has been off", index,
                 behavior.c_str());
        if (behavior == "steam" && !systemInfo.capabilities.dualBoiler)
            steamSwitchOn = true;
        break;
#endif
    }
}

void Controller::runButtonBehavior(const String &behavior, bool pressed) {
    if (behavior == "" || behavior == "none") {
        return;
    }
    if (behavior == "brew") {
        handleBrewButton(pressed);
    } else if (behavior == "steam") {
        handleSteamButton(pressed);
    } else if (behavior == "water") {
        handleWaterButton(pressed);
    } else if (behavior == "flush") {
        handleFlushButton(pressed);
    } else {
        handleProfileButton(pressed, behavior); // anything else is a profile id
    }
}

void Controller::handleBrewButton(bool pressed) {
    if (!pressed) { // latching switch flipped off
        if (getMode() == MODE_BREW) {
            deactivate();
            clear();
        } else if (getMode() == MODE_WATER) {
            deactivate();
        }
        return;
    }
    switch (getMode()) {
    case MODE_STANDBY:
        deactivateStandby();
        break;
    case MODE_BREW:
        if (!isActive()) {
#ifndef GAGGIMATE_HEADLESS
            // Match the warning screen's Ignore action: a second momentary brew
            // switch activation confirms the brew with activate(true).
            if (settings.isMomentaryButtons() && ui != nullptr && ui->isBrewConfirmVisible()) {
                activate(true);
                break;
            }
#endif
#if defined(GM_DRINKS) && !defined(GAGGIMATE_HEADLESS)
            if (DrinksPlugin::instance().askBeforeBrew())
                break; // the group still warms: the drinks screen asks, a second press brews
#endif
#ifdef GM_BREW_GUARD
            activate(takeBrewAsk());
#else
            activate();
#endif
        } else if (settings.isMomentaryButtons()) { // second press stops the shot
            deactivate();
            clear();
        }
        break;
    case MODE_WATER:
        activate();
        break;
    case MODE_STEAM:
        deactivate();
        setMode(MODE_BREW);
        break;
    default:
        break;
    }
}

void Controller::handleSteamButton(bool pressed) {
    if (systemInfo.capabilities.dualBoiler) {
        if (pressed)
            toggleSteamHeater();
        return;
    }
    if (pressed) {
        if (getMode() != MODE_STEAM) {
            setMode(MODE_STEAM);
        } else if (settings.isMomentaryButtons()) { // second press leaves steam mode
            deactivate();
            setMode(MODE_BREW);
        }
    } else if (getMode() == MODE_STEAM) {
        deactivate();
        setMode(MODE_BREW);
    }
    if (!settings.isMomentaryButtons()) {
        steamSwitchOn = pressed; // the "steam switch left on" warning only makes sense for a latching switch
    }
}

void Controller::handleWaterButton(bool pressed) {
    if (systemInfo.capabilities.dualBoiler) {
        if (getMode() == MODE_STANDBY) {
            waterButtonPressed = false;
            return;
        }

        if (pressed) {
            waterButtonPressed = true;
            return;
        }

        if (!waterButtonPressed) {
            return;
        }
        waterButtonPressed = false;
        waterValveActive = !waterValveActive;
        if (waterValveActive) {
            pluginManager->trigger("controller:waterValve:activate");
        } else {
            pluginManager->trigger("controller:waterValve:deactivate");
        }
        return;
    }

    if (pressed) {
        if (getMode() != MODE_WATER) {
            setMode(MODE_WATER);
        } else if (!isActive()) {
            activate();
        } else if (settings.isMomentaryButtons()) { // second press stops the water
            deactivate();
        }
    } else if (getMode() == MODE_WATER && isActive()) {
        deactivate();
    }
}

void Controller::handleFlushButton(bool pressed) {
    if (!pressed) {
        onFlushRelease(); // ends a hold-to-flush, otherwise nothing: a release must not cut a flush short
        return;
    }
    if (getMode() == MODE_STANDBY) {
        deactivateStandby();
    }
    if (getMode() != MODE_BREW && !isActive()) {
        setMode(MODE_BREW); // land in brew mode so the flush UI renders, never mid-process
    }
    onFlush(); // no-op while a process runs, so repeated presses don't queue
}

void Controller::handleProfileButton(bool pressed, const String &id) {
    if (!pressed) { // latching switch flipped off
        deactivate();
        clear();
        return;
    }
    if (getMode() == MODE_STANDBY) {
        deactivateStandby();
        return;
    }
    if (getMode() != MODE_BREW) {
        setMode(MODE_BREW);
    }
    if (isActive()) { // pressing again stops the running shot
        deactivate();
        clear();
        return;
    }
    std::vector<String> profileIds = profileManager->listProfiles();
    if (std::find(profileIds.begin(), profileIds.end(), id) != profileIds.end() && profileManager->selectProfile(id)) {
#ifdef GM_BREW_GUARD
        activate(takeBrewAsk());
#else
        activate();
#endif
    }
}

#ifdef GM_DRINKS
bool Controller::drinkGrindsNow() {
    if (mode != MODE_BREW || drinkStore == nullptr || drinkGround || !drinks::grindAvailable(this))
        return false;
    // Only while the machine brews the selected drink: a profile picked by hand, or a utility one, brews at once.
    drinks::Drink drink;
    return drinkStore->selected(drink) && drink.grindFirst && drink.profileId == profileManager->getSelectedProfile().id.c_str();
}

bool Controller::selectDrink(const std::string &id) {
    if (drinkStore == nullptr)
        return false;
    {
        drinks::Drink before;
        if (!drinkStore->selected(before) || before.id != id)
            drinkGround = false; // another drink grinds afresh
    }
    // Remembered only once its profile is selected, so that the selection never names a drink that cannot brew. A save
    // from the web can change the drink in between: then the profile is selected again from the drink as stored.
    drinks::Drink drink;
    bool applied = false;
    const String before = profileManager->getSelectedProfile().id;
    for (int attempt = 0; attempt < 3 && !applied; attempt++) {
        const auto list = drinkStore->list();
        const auto it = std::find_if(list.begin(), list.end(), [&id](const drinks::Drink &d) { return d.id == id; });
        if (it == list.end() || !profileManager->selectProfile(it->profileId.c_str()))
            break;
        drink = drinks::Drink();
        applied = drinkStore->select(id, drink, &it->profileId);
        if (!applied && drink.id != id)
            break; // deleted in between
    }
    if (!applied) {
        // A selection that failed leaves the profile as it was.
        if (profileManager->getSelectedProfile().id != before)
            profileManager->selectProfile(before);
        return false;
    }
    // Only the profile in memory changes: the drink's weight never overwrites the profile's own.
    Profile &profile = profileManager->getSelectedProfile();
    const float adjust = drinks::weightAdjustment(drink, profile.isVolumetric() ? profile.getTotalVolume() : 0.0f);
    if (adjust != 0.0f) {
        profile.adjustVolumetricTarget(adjust);
        handleProfileUpdate();
    }
    return true;
}
#endif

void Controller::handleProfileUpdate() {
    pluginManager->trigger("boiler:targetTemperature:change", "value", profileManager->getSelectedProfile().temperature);
    pluginManager->trigger("controller:targetDuration:change", "value", profileManager->getSelectedProfile().getTotalDuration());
    pluginManager->trigger("controller:targetVolume:change", "value", profileManager->getSelectedProfile().getTotalVolume());
}

void Controller::loopLogicTask(void *arg) {
    TickType_t lastWake = xTaskGetTickCount();
    auto *controller = static_cast<Controller *>(arg);
    while (true) {
        controller->loopLogic();
        xTaskDelayUntil(&lastWake, pdMS_TO_TICKS(controller->getMode() == MODE_STANDBY ? 1000 : PROGRESS_INTERVAL));
    }
}

void Controller::onSteamLevelRead(bool low) {
    if (!steamLevelKnown.load() || steamBoilerLow != low)
        ESP_LOGI("Controller", "Boiler water level: %s", low ? "low" : "OK");
    if (steamBoilerLow && !low) {
        steamRefillClearedAt = millis();
        steamRefillPostClear = true;
    }
    if (low)
        steamRefillPostClear = false;
    steamBoilerLow = low;
    steamLevelKnown = true;
}

void Controller::toggleSteamHeater() {
    if (!isSteamControlsAvailable() || !systemInfo.capabilities.dualBoiler || mode == MODE_STANDBY)
        return;
    steamHeaterActive = !steamHeaterActive;
    if (settings.getDefaultSteamMode() == 2)
        settings.setPersistentSteamState(steamHeaterActive);
    pluginManager->trigger(steamHeaterActive ? "boiler:steamHeater:activate" : "boiler:steamHeater:deactivate");
}

void Controller::toggleWaterValve() {
    if (!systemInfo.capabilities.dualBoiler || mode == MODE_STANDBY)
        return;
    handleWaterButton(true);
    handleWaterButton(false);
}
