#ifndef GAGGIMATECONTROLLER_H
#define GAGGIMATECONTROLLER_H
#include "ControllerConfig.h"
#include "GaggiMateServer.h"
#include <array>
#include <atomic>
#include <freertos/queue.h>
#include <memory>
#include <peripherals/DigitalInput.h>
#include <peripherals/DistanceSensor.h>
#include <peripherals/FlowSensor.h>
#include <peripherals/HardwareScale.h>
#include <peripherals/Heater.h>
#include <peripherals/HeaterCoordinator.h>
#include <peripherals/LedController.h>
#include <peripherals/Max31855Thermocouple.h>
#include <peripherals/PressureSensor.h>
#include <peripherals/Pump.h>
#include <peripherals/PwmLight.h>
#include <peripherals/SimpleRelay.h>
#include <peripherals/addons/GearpumpAddon.h>
#include <vector>

constexpr double PING_TIMEOUT_SECONDS = 20.0;
constexpr unsigned long LED_HEALTH_CHECK_INTERVAL_MS = 5000;
constexpr unsigned long TANK_LEVEL_SEND_INTERVAL_MS = 5000;

constexpr int DETECT_EN_PIN = 40;
constexpr int DETECT_VALUE_PIN = 11;

class GaggiMateController {
  public:
    explicit GaggiMateController(String version);
    void setup(void);
    void loop(void);

    void registerBoardConfig(ControllerConfig config);
#ifdef GM_STM32_SLOTS
    // True while a trial image may confirm itself (fork/docs/STM32-PORT.md 13.5): linked, a message from the module in the
    // last 5 s, no error, pump and valve off. gm_slots_poll() and the task watchdog check the 60 s and the marks.
    bool slotConfirmReady(unsigned long now) const;
#endif

  private:
    void clearRetainedOutputDemands();
    void detectBoard();
    void detectAddon();
    void loadMachineHardware();
    void storeMachineHardware(const gm::MachineHardwareSettings &settings);
    void updateDualBoilerOutputs(unsigned long now);
    void handlePing();
    void handlePingTimeout(void);
    void stopOutputs();
    void thermalRunawayShutdown(void);
    void startPidAutotune(void);
    void stopPidAutotune(void);
    void sendSensorData(void);
    void sendTankLevel();
    void handleSerialCommand(char c);
    bool isBondingSwitchOn() const;

    ControllerConfig _config = ControllerConfig{};
    GaggiMateServer _comms;

    std::unique_ptr<TemperatureSensor> brewTemperature;
    std::unique_ptr<TemperatureSensor> steamTemperature;
    std::unique_ptr<Heater> heater;
    std::unique_ptr<Heater> heater2;
    std::unique_ptr<HeaterCoordinator> heaterCoordinator;
    std::unique_ptr<Pump> pump;
    std::unique_ptr<SimpleRelay> valve;
    std::unique_ptr<SimpleRelay> alt;
    std::unique_ptr<SimpleRelay> refill;
    std::unique_ptr<SimpleRelay> aux;
    std::unique_ptr<PwmLight> lights;
    std::unique_ptr<PwmLight> baristaLight;
    std::unique_ptr<DigitalInput> brewBtn;
    std::unique_ptr<DigitalInput> steamBtn;
    std::unique_ptr<DigitalInput> waterBtn;
    std::unique_ptr<DigitalInput> waterSense;
    std::unique_ptr<DigitalInput> tankLevel;
    std::atomic<bool> steamLevelLow{true};
    std::atomic<bool> steamLevelKnown{false};
    std::atomic<bool> tankLevelOK{false};
    std::atomic<float> steamRequestedSetpoint{0.0f};
    unsigned long lastSensorSend = 0;
    std::unique_ptr<PressureSensor> pressureSensor;
    std::unique_ptr<LedController> ledController;
    std::unique_ptr<DistanceSensor> distanceSensor;
    QueueHandle_t hardwareRequests = nullptr;
    std::atomic<bool> controllerErrorPending{false};
    std::atomic<bool> hardwareSessionReady{false};
    bool hardwareConfigurationError = false;
    bool hardwareConfigurationStored = false;
    bool hardwareConfigurationAccepted = false;
    gm::MachineHardwareSettings machineHardware = gaggimate_MachineHardwareSettings_init_zero;
    std::unique_ptr<ADSAdc> adc;
    std::unique_ptr<FlowSensor> flowSensor;
    std::unique_ptr<HardwareScale> hardwareScale;

    std::unique_ptr<GearpumpAddon> gearpumpAddon;

    std::array<char, 128> albaSwTxBuffer{};
    std::array<char, 128> albaSwRxBuffer{};
    std::unique_ptr<SoftWire> albaComms;
    std::unique_ptr<SoftWireBus> albaBus;

    std::vector<ControllerConfig> configs;

    String _version;
    unsigned long lastPingTime = 0;
    unsigned long lastLedHealthCheck = 0;
    unsigned long lastTankLevelSend = 0;
    size_t errorState = ERROR_CODE_NONE;

    const char *LOG_TAG = "GaggiMateController";
#ifdef GM_STM32_SLOTS
    // Last in the class, so that no declaration above moves: the stock controller's ELF records their line numbers.

  public:
    // Asked on the comms task before the controller resets into the bootloader for an update (fork/docs/STM32-PORT.md 13.6).
    // True if the machine is idle (pump power 0, valve closed, no heater setpoint, no autotune); every output is then
    // switched off.
    bool slotEnterUpdate();

  private:
    // When the module last sent a message: a ping or a control message (handlePing()). Unlike lastPingTime it is not reset
    // when the link comes up, so a reconnect alone never lets slotConfirmReady() confirm a trial image.
    std::atomic<unsigned long> lastModulePingTime{0}; // written on the comms task, read on the loop task
#endif
#ifdef GM_HEATER_RISE_GUARD
    // Last in the class, as above, so that the stock controller's declarations keep their line numbers.

  public:
    // T-77: with GM_HEATER_RISE_TRIP, stops the heater, as an over-temperature does, when it runs hard and the boiler's
    // reading does not rise (peripherals/HeaterRiseGuard.h); no build sets that flag (T-95). Call it on the loop task after
    // each loop(); upstream would call it inside loop(). While the temperature error is latched it also stops any output
    // that a racing command switched back on, with or without the flag.
    void checkHeaterRise(unsigned long now);

  private:
    void holdRunawayLatch();
#endif
#ifdef GM_PLATFORM_STM32
    // After the block above and for the same reason, last in the class.

  public:
    // Called on the loop task after each loop() pass (T-72, gm_pressure_guard_logic.h). Raises the pressure sensor error when
    // the pressure reading has been stale for a second while the pump regulates on it, and clears it once samples have come
    // again for a second.
    void checkPressureReading();

    // Called when the zero-cross watchdog (gm_zero_cross.h; T-71, fork/docs/STM32-PORT.md 16) found the edges gone with the
    // pump on, and already holds the pump's gate off. Stops every output and latches ERROR_CODE_ZERO_CROSS, reported to the
    // module, until a restart. On the loop task.
    void zeroCrossShutdown();

    // T-83: the brew and steam switches' tasks mark the task watchdog's slots from here on. Once, on the loop task, right
    // after setup() and before the loop's first mark, so each gets its full timeout from the end of start-up.
    void watchSwitchTasks();
#endif
};

#endif // GAGGIMATECONTROLLER_H
