#ifndef CONTROLLER_H
#define CONTROLLER_H

#include "DeviceIdentity.h"
#include "GaggiMateClient.h"
#include "PluginManager.h"
#include "Settings.h"
#include "SystemInfo.h"
#include <WiFi.h>
#include <atomic>
#include <display/core/ButtonHandler.h>
#include <display/core/ProfileManager.h>
#include <display/core/WarningManager.h>
#include <display/core/process/Process.h>
#include <display/drivers/Driver.h>
#include <display/util/ApChannel.h>
#include <display/util/HomeWifiAnswer.h>
#include <display/util/HomeWifiRetry.h>
#include <memory>
#include <mutex>
#include <vector>
#ifdef GM_AUTOTUNE_REST
#include <AutotuneRest.h> // fork/display
#endif
#ifdef GM_DRINKS
#include <DrinkStore.h> // fork/display
#endif
#ifdef GM_STEAM_REFILL
#include <SteamLog.h>    // fork/display
#include <SteamRefill.h> // fork/display
#endif
#ifndef GAGGIMATE_HEADLESS
#include <display/ui/default/DefaultUI.h>
#endif

const IPAddress WIFI_AP_IP(4, 4, 4, 1); // the IP address the web server, Samsung requires the IP to be in public space
const IPAddress WIFI_SUBNET_MASK(255, 255, 255, 0); // no need to change: https://avinetworks.com/glossary/subnet-mask/

enum class VolumetricMeasurementSource { INACTIVE, FLOW_ESTIMATION, BLUETOOTH, HARDWARE };

// What the display's standby label reports; shared with the web UI so headless users see the same thing.
enum SystemState {
    SYSTEM_STARTING,
    SYSTEM_WAITING_CONTROLLER,
    SYSTEM_READY,
    SYSTEM_UPDATING,
    SYSTEM_AUTOTUNING,
    SYSTEM_PROTOCOL_MISMATCH,
    SYSTEM_ERROR
};
const char *systemStateKey(SystemState state);

class Controller {
  public:
    Controller() = default;

    void setup();
    void connect();
    void loop();
    void loopLogic();
    void loopControl();

    void setMode(int newMode);
    void setAutomaticMode(int newMode); // a mode not asked for by a person; a plugin may hold it back
    void setTargetTemp(float temperature);
    void setPressureScale();
    void setScaleFactors();
    void setMachineHardware();
    bool isMachineHardwareReady() const {
        return !systemInfo.capabilities.dualBoiler ||
               (hardwareSessionReady && appliedHardwareHash == machineHardwareHash(settings.getMachineHardware()));
    }
    bool isMachineHardwareError() const { return hardwareConfigurationError; }
    void setPumpModelCoeffs();
    void setHeaterSettings();
    void setTargetGrindDuration(int duration);
    void setTargetGrindVolume(double volume);

    int getMode() const;

    float getTargetTemp() const;
#ifdef GM_DISPLAY_LOG
    float getBoilerSetpoint() const { return lastBoiler.setpoint; } // as sent to the controller, for the display's log
#endif
    float getTargetSteamTemp() const;
    int getTargetGrindDuration() const;
    virtual float getCurrentTemp() const { return currentTemp; }
    virtual float getCurrentSteamTemp() const { return currentSteamTemp; }
    bool isActive() const;
    bool isGrindActive() const;
    bool isBrewActive() const;
    bool isUpdating() const;

    // The home Wi-Fi still has time to answer after the start: too early to call it missing.
    bool isWifiJoining() const { return wifiJoining; }
    bool isAutotuning() const;
    bool isReady() const;
#ifdef GM_GROUP_WARMUP
    // The boost warm-up holds shots and flushes back: the boiler is above brew temperature (fork/display/GroupWarmup.h).
    // With a cool or a utility profile selected it holds flushes only.
    bool isBrewHeldByGroupWarmup() const;
    bool isFlushHeldByGroupWarmup() const;
    struct GroupWarmupStatus {
        uint8_t phase;             // group_warmup::Phase
        uint32_t boostSecondsLeft; // GroupWarmup::boostSecondsLeft()
        uint8_t group;             // GroupWarmup::Group: 0 unknown, 1 warming, 2 warm
        int32_t groupSecondsLeft;  // GroupWarmup::groupSecondsLeft(): -1 unknown, 0 warm
        float groupTempC;          // GroupWarmup::groupTempC(): estimate, shown C; < 0 unknown
    };
    GroupWarmupStatus getGroupWarmupStatus() const;
#endif
#ifdef GM_BREW_GUARD
    // The boiler's temperature at the start of a shot, and cooling it through the steam wand (fork/display/BrewGuard.h).
    enum class CoolingState : uint8_t { NotOffered, Possible, Running, TankLow };
    struct BrewGuardStatus {
        uint8_t hold;               // brew_guard::Hold: 0 shots start, 1 held by the boost warm-up, 2 the boiler is too hot
        float limit;                // no shot above this, C
        int32_t secondsToLimit;     // -1 unknown, 0 while no shot is held for the temperature
        bool offTarget;             // a shot asks first
        CoolingState cooling;       // whether startCooling() would start
        int32_t coolingSecondsLeft; // -1 unknown or not running
        uint8_t coolingResult;      // brew_guard::Result: how the last cooling ended
        float coolingGoal;          // where the running or the last cooling ends, C; 0 before the first
    };
    BrewGuardStatus getBrewGuard() const;
    bool isBrewOffTarget() const;
    // Runs cold water through the boiler and out of the steam wand; the caller has told the user to open the steam valve.
    // deactivate() stops it. It ends at the brew temperature, or with `toCold` at brew_guard::COLD_C and in Standby.
    void startCooling(bool toCold = false);
#endif
    bool isVolumetricAvailable() const;
    bool isSDCard() const { return sdcard; }
    virtual float getTargetPressure() const { return targetPressure; }
    virtual float getTargetFlow() const { return targetFlow; }
    virtual float getCurrentPressure() const { return pressure; }
    virtual float getCurrentPuckFlow() const { return currentPuckFlow; }
    virtual float getCurrentPumpFlow() const { return currentPumpFlow; }
    virtual float getCurrentPumpPower() const { return currentPumpPower; }
    virtual float getCurrentHeaterPower() const { return currentHeaterPower; }
    virtual float getCurrentPuckResistance() const { return currentPuckResistance; }
    virtual float getCurrentCoffeeVolume() const { return currentCoffeeVolume; }
    virtual float getCurrentWaterPumped() const { return currentWaterPumped; }

    bool isTaskHealthy() const { return is_task_healthy(eTaskGetState(logicTaskHandle)); }

    void autotune(int testTime, int samples, int heaterWattage);
#ifdef GM_AUTOTUNE_REST
    bool isAutotuneWaiting() const; // asked for, but held back until the boiler is at rest
    void dropWaitingAutotune();     // ends one that has not been sent; a running one is the controller's
#endif
    void startProcess(Process *process);
    // Dereferencing the returned pointers requires holding getProcessLock() — the
    // logic task and control entry points delete them at any time (GM-147).
    Process *getProcess() const { return currentProcess.get(); }
    Process *getLastProcess() const { return lastProcess.get(); }
    std::recursive_mutex &getProcessLock() const { return processMutex; }
    Settings &getSettings() { return settings; }
    const char *getDeviceId() const { return identity.get(); }
    ProfileManager *getProfileManager() { return profileManager; }
#ifdef GM_DRINKS // the fork's drinks (#381)
    DrinkStore *getDrinkStore() { return drinkStore; }
    // Selects the drink: its profile, with the brew ending at the drink's weight. False when there is no such drink.
    bool selectDrink(const std::string &id);
    // The next press grinds for the selected drink rather than brews (#424).
    bool drinkGrindsNow();
    // The selected drink's coffee is ground and waits for its brew.
    bool drinkIsGround() const { return drinkGround; }
#endif
#ifndef GAGGIMATE_HEADLESS
    DefaultUI *getUI() const { return ui; }
    bool areGaugeSetpointsInside() const { return gaugeSetpointsInside; }
#endif
    bool isErrorState() const { return error > 0; }
    int getError() const { return error; }
    SystemState getSystemState() const;
    String getSystemStateMessage() const;
    // Drop the paired controller and pair with the next one found; safe from any task.
    void forgetController() { forgetControllerRequested = true; }

    // Event callback methods
    void updateLastAction();
    unsigned long getLastActionAt() const { return lastAction; }
    void raiseTemp();
    void lowerTemp();
    void toggleSteamHeater();
    void setBrewHeaterTestActive(bool active) { brewHeaterTestActive = active; }
    void toggleWaterValve();
    bool isWaterValveActive() const { return waterValveActive; }
    bool isSteamControlsAvailable() const { return systemInfo.capabilities.dualBoiler; }
    bool isSteamHeaterActive() const { return systemInfo.capabilities.dualBoiler ? steamHeaterActive : mode != MODE_STANDBY; }
    void raiseSteamTemp();
    void lowerSteamTemp();
    void raiseBrewTarget();
    void lowerBrewTarget();
    void raiseGrindTarget();
    void lowerGrindTarget();
    void activate(bool ignoreWarnings = false);
    void cancelBrewConfirm();
    void deactivate();
    void clear();
    void activateGrind();
    void deactivateGrind();
    void activateStandby();
    void deactivateStandby();
    void onOTAUpdate();
    void onScreenReady();
    void onTargetToggle();
    void onTargetChange(ProcessTarget target);
    void onProfileSave() const;
    void onProfileSaveAsNew();
    void onVolumetricMeasurement(double measurement, VolumetricMeasurementSource source);
    VolumetricMeasurementSource getActiveScaleSource() const;
    VolumetricMeasurementSource getEffectiveScaleSource() const;
    VolumetricMeasurementSource getGrindScaleSource() const;
    VolumetricMeasurementSource getPreferredScaleSource() const;
    bool isScaleSourceHealthy(VolumetricMeasurementSource source) const;
    String getActiveScaleSourceName() const;
    bool isBluetoothScaleHealthy() const;
    bool isHardwareScaleHealthy() const;
    float getHardwareScaleCell1Weight() const { return hardwareScaleCell1Weight.load(); }
    float getHardwareScaleCell2Weight() const { return hardwareScaleCell2Weight.load(); }
    bool isHardwareScaleCell1Valid() const { return hardwareScaleCell1Valid.load(); }
    bool isHardwareScaleCell2Valid() const { return hardwareScaleCell2Valid.load(); }
    void onFlush();
    void onFlushRelease(); // ends a hold-to-flush; no-op otherwise
    int getWaterLevel() const {
        if (tankLevelPresent)
            return tankLevelOK ? 100 : 0;
        float reversedLevel = static_cast<float>(settings.getEmptyTankDistance()) -
                              static_cast<float>(std::min(settings.getEmptyTankDistance(), tofDistance));
        float range = static_cast<float>(settings.getEmptyTankDistance() - settings.getFullTankDistance());
        return static_cast<int>(std::min(reversedLevel / range * 100.0f, 100.0f));
    };
    int getTofDistance() const { return tofDistance; }

    void onVolumetricDelete();
    bool isLowWaterLevel() const { return getWaterLevel() < 20; };
    bool isTankLevelOK() const {
        if (tankLevelPresent)
            return tankLevelOK;
        return !usesAlbaTankLevel() || (hasTankLevelReading() && !isLowWaterLevel());
    }
    bool isSteamRefillTankLevelOK() const {
        if (tankLevelPresent)
            return tankLevelOK;
        return !settings.getAlbaRefillInterlock() || isTankLevelOK();
    }
    bool hasTankLevel() const { return tankLevelPresent || usesAlbaTankLevel(); }
    bool hasTankLevelReading() const {
        if (tankLevelPresent)
            return tankLevelKnown.load();
        return usesAlbaTankLevel() && tofLevelKnown.load() &&
               uint32_t(millis() - lastTofReading.load()) < ALBA_TANK_READING_TIMEOUT_MS;
    }
    bool hasSteamLevel() const { return systemInfo.capabilities.dualBoiler && settings.getSteamLevelEnabled(); }
    bool hasSteamLevelReading() const { return steamLevelKnown.load(); }
    bool isSteamBoilerLow() const { return steamBoilerLow; }
    bool isSteamSwitchOn() const { return steamSwitchOn; }
#ifdef GM_BREW_GUARD
    // As far as a sensor tells; false without one.
    bool isTankLow() const { return (tankLevelPresent || systemInfo.capabilities.tof) && isLowWaterLevel(); }
#endif
    bool isFlushPending() const { return flushPending; }
    WarningManager &getWarnings() { return warnings; }
    const WarningManager &getWarnings() const { return warnings; }

    SystemInfo getSystemInfo() const { return systemInfo; }

    GaggiMateClient *getClientController() { return &comms; }

  private:
    // Initialization methods
    void setupPanel();
    void seedSDCard();
    void setupBluetooth();
    void onSystemInfo(const char *hardware, const char *version, uint32_t protocolVersion, bool dimming, bool pressure,
                      bool ledControl, bool tof, bool dualBoiler, std::vector<uint32_t> addons);
    // Connected to a controller too old to speak the framed protocol: drive the
    // same path as a protocol-version mismatch (OTA recovery only). infoJson is
    // the legacy INFO characteristic contents (hardware/version/capabilities).
    void onIncompatibleController(const String &infoJson);
    void setupWifi();
    void pollWifiJoin();
    void onWifiJoined();
    void scanForApChannel();
    void searchApChannel();
    bool openAccessPoint(uint8_t channel);
    void startAccessPoint(uint8_t channel);
    void leaveAccessPoint();
    void giveUpHomeWifi();
    void returnToApChannel();
    void loadIdentity(bool radioReady);

    // Functional methods
    void updateControl();
#ifdef GM_GROUP_WARMUP
    float applyGroupWarmup(float shownTarget, float boilerTarget, bool active);
#endif
#ifdef GM_BREW_GUARD
    CoolingState coolingStateLocked() const;
    bool canCoolToColdLocked() const;
    bool startCoolingProcess(bool toCold);
    // Set while a cooling to cold runs, for however it ends. Nothing else starts until Standby is selected.
    std::atomic<bool> standbyAfterCooling{false};
    void selectStandbyAfterCooling();
    bool updateCoolingLocked();
    void rememberBrewAsk();
    bool takeBrewAsk();
#endif
    // Switch the BLE connection interval based on whether a process is running.
    // force re-applies even if the desired state is unchanged (use on connect).
    void applyConnectionPriority(bool force = false);
#ifdef GM_AUTOTUNE_REST
    void pollWaitingAutotune(); // sends an autotune that waits for the boiler to rest once it does, or gives it up
#endif

    // Process lifecycle (GM-147): the *Locked helpers assume processMutex is held and
    // collect the event ids to fire; the public wrappers dispatch them after unlocking
    // so plugin handlers never run under the lock (avoids lock-order inversions).
    bool isActiveLocked() const { return currentProcess != nullptr && currentProcess->isActive(); }
    void startProcessLocked(std::unique_ptr<Process> process, std::vector<const char *> &events);
    void deactivateLocked(std::vector<const char *> &events);
    void afterDeactivate();
    // Relax the BLE interval only once the stop command has been acknowledged (see afterDeactivate()).
    bool relaxPending = false;
    unsigned long relaxRequestedAt = 0;
    static const unsigned long RELAX_TIMEOUT_MS = 1000;
    void clearLocked(std::vector<const char *> &events);
    void dispatchEvents(const std::vector<const char *> &events);

    // Event handlers
    void onTempRead(float temperature);
    void onPressureRead(float pressure);

    // Physical buttons (GM-200): raw edges -> ButtonHandler -> behavior handlers. `pressed`
    // false only reaches the handlers for latching switches; momentary presses toggle.
    ButtonHandler::Config buttonConfig() const;
    void onButtonEvent(uint8_t index, ButtonHandler::Event event);
    void runButtonBehavior(const String &behavior, bool pressed);
    void handleBrewButton(bool pressed);
    void handleSteamButton(bool pressed);
    void handleWaterButton(bool pressed);
    void handleFlushButton(bool pressed);
    void handleProfileButton(bool pressed, const String &id);
    void handleProfileUpdate();

    // Private Attributes
    Driver *driver = nullptr;
#ifdef GM_DRINKS
    DrinkStore *drinkStore = nullptr;
    // The selected drink grinds first (#424): set once its grind has started, so the next press brews; cleared by that
    // brew and by another drink. A switch left on never brews: the switch acts only when it changes.
    bool drinkGround = false;
#ifdef GM_BREW_GUARD
    bool drinkGroundAnswered = false; // the question before that grind was answered with Brew
#endif
#endif
#ifndef GAGGIMATE_HEADLESS
    DefaultUI *ui = nullptr;
    bool gaugeSetpointsInside = false;
#endif
    GaggiMateClient comms;
    ButtonHandler buttons;
    hw_timer_t *timer = nullptr;
    Settings settings;
    DeviceIdentity identity;
    PluginManager *pluginManager{};
    ProfileManager *profileManager{};
    WarningManager warnings;

    int mode = MODE_BREW;
    float currentTemp = 0.0f;
    float currentSteamTemp = 0.0f;
    float pressure = 0.0f;
    float targetPressure = 0.0f;
#ifdef GM_STEAM_REFILL
    steam_refill::Tracker steamRefill; // what the steam pump puts back (#86); used by updateControl() only
    steam_refill::Log steamLog;        // and what the display's log keeps of it
#endif
    float currentPuckFlow = 0.0f;
    float currentPumpFlow = 0.0f;
    float currentPumpPower = 0.0f;
    float currentHeaterPower = 0.0f;
    float currentPuckResistance = 0.0f;
    float currentCoffeeVolume = 0.0f;
    float currentWaterPumped = 0.0f;
    float targetFlow = 0.0f;
    int tofDistance = 0;

    SystemInfo systemInfo{};

    // Last control values sent to the controller. updateControl() only
    // transmits components that differ from these (the controller is stateful
    // and delivery is acknowledged). Cleared on (re)connect, a dropped frame and link settle.
    BoilerCommand lastBoiler{};
    BoilerCommand lastBoiler2{};
    PumpCommand lastPump{};
    // Reused under processMutex; sendBatch copies the payloads into its queue.
    // Keep this large protobuf batch off the UI task's limited stack.
    gm::Payload controlBatch[8];
    RelayCommand lastRelay{};
    RelayCommand lastRefill{};
    RelayCommand lastWater{};
    bool lastAlt = false;
    std::atomic<bool> controlStateSent{false};
    std::atomic<bool> stateResendPending{false}; // set from comms threads, serviced in loop()
    std::atomic<bool> forgetControllerRequested{false}; // set by forgetController(), serviced in loop()
    unsigned long settleResendAt = 0;            // one full re-send once a fresh link has settled (0 = none)
    static const unsigned long STATE_SETTLE_RESEND_MS = 5000;
    void requestStateResend() { stateResendPending = true; }

    // BLE connection-interval priority: tight while a process runs, relaxed when
    // idle (frees radio airtime for Wi-Fi). Tracks the last requested state.
    bool connLowLatency = false;

    // Guards currentProcess/lastProcess lifecycle across tasks (UI, AsyncTCP, BLE
    // callbacks, logic task). Recursive: locked composites call locked primitives.
    mutable std::recursive_mutex processMutex;
    std::unique_ptr<Process> currentProcess;
    std::unique_ptr<Process> lastProcess;

    unsigned long grindActiveUntil = 0;
    unsigned long lastPing = 0;
    unsigned long lastProgress = 0;
    unsigned long lastAction = 0;
    bool loaded = false;
    bool updating = false;
    bool autotuning = false;
#ifdef GM_AUTOTUNE_REST
    AutotuneRest autotuneRest;
    mutable std::mutex autotuneRestMutex; // the comms callbacks, the logic task and whoever changes the mode
#endif
    bool isApConnection = false;
    bool wifiJoining = false; // from the start until joined or WIFI_CONNECT_TIMEOUT_MS
    enum class ApSearch { None, Scanning, Measuring };
    ApSearch apSearch = ApSearch::None; // the search for the access point's channel, before it opens or when it turned noisy
    unsigned long apScanStartedAt = 0;
    ApChannel apChannel;
    size_t apMeasured = 0;
    uint8_t apChannelInUse = 0;
    unsigned long apChannelReturnedAt = 0;
    ApChannelWatch apChannelWatch;
    HomeWifiRetry homeWifiRetry;
    HomeWifiLoss homeWifiLoss;
    HomeWifiUse homeWifiUse;
    HomeWifiAnswer homeWifiAnswer;
    bool homeWifiUnusable = false; // why the access point opened: joined, but without answers
    unsigned long wifiJoinStartedAt = 0;
    // WiFi up/down is signalled (flag only) from the Arduino WiFi event task and
    // acted on in loop(): doing server/socket/mDNS start-stop in that small-stack
    // callback corrupted the heap under load. See setupWifi() + loop().
    volatile bool wifiConnectedPending = false;
    volatile bool wifiDisconnectedPending = false;
    bool initialized = false;
    bool screenReady = false;
    bool waitingForController = false;
    unsigned long connectStartTime = 0;
    // Re-send the config burst for a few seconds after a (re)connect (see loop()).
    unsigned long configResendUntil = 0;
    unsigned long lastConfigResend = 0;
    static const unsigned long CONFIG_RESEND_WINDOW_MS = 8000;
    static const unsigned long CONFIG_RESEND_INTERVAL_MS = 1000;
    bool processCompleted = false;
    std::atomic<uint32_t> appliedHardwareHash{0};
    std::atomic<bool> hardwareSessionReady{false};
    std::atomic<bool> hardwareConfigurationError{false};
    std::atomic<bool> brewHeaterTestActive{false};
    bool steamHeaterActive = false;
    bool steamReady = false;
    bool steamSwitchOn = false;
    bool flushPending = false; // no flush since entering brew mode, waking up, or the last shot
    bool waterValveActive = false;
    bool waterButtonPressed = false;
    bool sdcard = false;
    void onSteamLevelRead(bool low);
    bool steamBoilerLow = false;
    bool usesAlbaTankLevel() const {
        return systemInfo.capabilities.dualBoiler && !settings.getTankLevelEnabled() && systemInfo.capabilities.tof;
    }
    // Alba reports a filtered distance every five seconds; tolerate two missed
    // reports before preventing refill on a stale reading.
    static constexpr uint32_t ALBA_TANK_READING_TIMEOUT_MS = 15000;
    std::atomic<bool> tofLevelKnown{false};
    std::atomic<uint32_t> lastTofReading{0};
    std::atomic<bool> tankLevelKnown{false};
    std::atomic<bool> steamLevelKnown{false};
    bool tankLevelPresent = false;
    bool tankLevelOK = true;
    unsigned long steamRefillClearedAt = 0;
    bool steamRefillPostClear = false;
    int error = 0;

    // Bluetooth scale connection monitoring
    VolumetricMeasurementSource currentVolumetricSource = VolumetricMeasurementSource::INACTIVE;
    std::atomic<unsigned long> lastBluetoothMeasurement{0};
    std::atomic<unsigned long> lastHardwareMeasurement{0};
#ifdef NIGHTLY_BUILD
    // The virtual scale runs in parallel with a physical scale. If the selected
    // physical source stops reporting, preserve continuity by applying the
    // estimator's change since the last good physical measurement.
    double latestFlowEstimation = 0.0;
    double estimatorAtLastPhysicalMeasurement = 0.0;
    double lastPhysicalMeasurement = 0.0;
    double flowEstimationOffset = 0.0;
    bool flowEstimationValid = false;
    bool physicalMeasurementValid = false;
    bool physicalEstimatorBaselineValid = false;
#endif
    std::atomic<float> hardwareScaleCell1Weight{0.0f};
    std::atomic<float> hardwareScaleCell2Weight{0.0f};
    std::atomic<bool> hardwareScaleCell1Valid{false};
    std::atomic<bool> hardwareScaleCell2Valid{false};
    static const unsigned long BLUETOOTH_GRACE_PERIOD_MS = 1500; // 1.5 second grace period
    static const unsigned long HARDWARE_GRACE_PERIOD_MS = 1500;
    static const unsigned long CONTROLLER_WAITING_TIMEOUT_MS = 10000;

    xTaskHandle logicTaskHandle;

    static void loopLogicTask(void *arg);
};

#endif // CONTROLLER_H
