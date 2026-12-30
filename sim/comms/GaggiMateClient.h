// Mock of the display-side NanoPbComm facade. Same public surface the firmware
// uses, but instead of NimBLE it drives a local MockController and fires the
// response callbacks directly. Shadows lib/NanoPbComm/src/GaggiMateClient.h in
// the simulator build.
#pragma once

#include "GaggiMateComm.h"
#include "MachineHardwareSettings.h"
#include "MockController.h"
#include <Arduino.h>
#ifdef GM_REMOTE_LOG // as the module's env: the fork's plugins talk over J1 (SimJ1)
#include "SimJ1.h"
#endif
#include <cstdint>
#include <functional>
#include <vector>

// The firmware references unqualified `vector` in some signatures (it gets it
// transitively on-device); make it available wherever the comms header lands.
using std::vector;

// Protocol version the firmware checks against; report the same so there's no
// "protocol mismatch" path in the simulator.
namespace gm_proto {
static constexpr uint32_t PROTOCOL_VERSION = 9;
}

// Stand-in for the nanopb gm::Payload: a tagged command the build*() helpers
// produce and send()/sendBatch() apply to the MockController.
namespace gm {
struct Payload {
    enum Type {
        None,
        Ping,
        Boiler,
        Pump,
        Relay,
        Heater,
        PumpSettings,
        Autotune,
        PressureScale,
        ScaleFactors,
        Tare,
        HardwareScaleTare,
        Led
    } type = None;
    BoilerCommand boiler;
    PumpCommand pump;
    RelayCommand relay;
};
} // namespace gm

class OtaSender;

class GaggiMateClient {
  public:
    using ConnectionCallback = std::function<void(bool connected)>;
    using IncompatibleCallback = std::function<void(const String &info)>;
    using SystemInfoCallback =
        std::function<void(const char *hardware, const char *version, uint32_t protocolVersion, bool dimming, bool pressure,
                           bool ledControl, bool tof, bool dualBoiler, std::vector<uint32_t> addons)>;
    using SensorCallback =
        std::function<void(float temperature, float temperature2, float pressure, float puckFlow, float pumpFlow,
                           float puckResistance, float pumpPower, float heaterPower, float waterPumped)>;
    using ButtonCallback = std::function<void(uint8_t index, bool pressed)>;
    using AutotuneResultCallback =
        std::function<void(float kp, float ki, float kd, float kf, float delayS, float lagS, float rate)>;
    using VolumetricCallback = std::function<void(float volume)>;
    using ScaleCallback =
        std::function<void(float weight, float cell1Weight, float cell2Weight, bool cell1Valid, bool cell2Valid)>;
    using SteamLevelCallback = std::function<void(bool low)>;
    using TankLevelCallback = std::function<void(bool present, bool full)>;
    using MachineHardwareCallback = std::function<void(uint32_t hash, bool ready, bool error)>;
    using TofCallback = std::function<void(uint32_t distance)>;
    using ErrorCallback = std::function<void(int code)>;

    GaggiMateClient();

    void enableUart(uint8_t, uint8_t) {} // the mocked link has no wire
    void init(const String &deviceName);
    void loop();

    bool isReadyForConnection() const { return _initialized && !_down; }
    bool connectToServer();
    bool isConnected() const { return _connected; }
    void disconnect() { _connected = false; }
    void clearBonds() {} // the mocked link has no pairing

    uint32_t getLatencyMs() const { return 18; }
    uint32_t getLastLatencyMs() const { return 18; }
    bool hasLatency() const { return _connected; }
    uint32_t getRetransmits() const { return 0; }
    bool isIdle() const { return true; }
    void setLowLatency(bool) {}
    LinkType getLinkType() const { return _connected ? LinkType::Ble : LinkType::None; }
    int getRssi() const { return _connected ? -50 : 0; }
    OtaSender *getOtaSender() { return nullptr; }
#ifdef GM_REMOTE_LOG
    UartTransport *uartTransport() { return &_j1.module(); }
    void onPumpPass(std::function<void()> cb) { _pumpPassCb = std::move(cb); }
#endif

    // build*: compose a command without sending.
    gm::Payload buildPing();
    gm::Payload buildBoilerControl(uint8_t index, BoilerControlMode mode, float setpoint);
    gm::Payload buildPumpControl(uint8_t index, PumpControlMode mode, float power, float pressure, float flow);
    gm::Payload buildRelayControl(uint8_t index, bool open);
    gm::Payload buildHeaterSettings(float kp, float ki, float kd, float kf, bool heaterCoordinationEnabled, uint32_t handoverMs,
                                    float steamKp, float steamKi, float steamKd, float boilerDelayS = 0.0f,
                                    float boilerLagS = 0.0f, float boilerRate = 0.0f);
    gm::Payload buildPumpSettings(float a, float b, float c, float d, float commutationGain, float convergenceGain,
                                  float integralGain, float maxPower);
    gm::Payload buildAutotune(uint32_t testTime, uint32_t samples, uint32_t heaterWattage);
    gm::Payload buildPressureScale(float scale);
    gm::Payload buildTare();
    gm::Payload buildHardwareScaleTare();
    gm::Payload buildScaleFactors(float, float, uint16_t = 10, float = 0.80f, float = 0.80f) {
        return {gm::Payload::ScaleFactors};
    }
    gm::Payload buildLedControl(const LedChannelCommand *channels, size_t count);

    void sendPing();
    void sendBoilerControl(uint8_t index, BoilerControlMode mode, float setpoint);
    void sendPumpControl(uint8_t index, PumpControlMode mode, float power, float pressure, float flow);
    void sendRelayControl(uint8_t index, bool open);
    void sendHeaterSettings(float kp, float ki, float kd, float kf, bool heaterCoordinationEnabled, uint32_t handoverMs,
                            float steamKp, float steamKi, float steamKd, float boilerDelayS = 0.0f, float boilerLagS = 0.0f,
                            float boilerRate = 0.0f);
    // The boiler step response of the last heater settings, "delay,lag,rate", for the sim's test hook.
    String lastBoilerStepResponse() const { return _lastBoilerStep; }
    // An autotune result as a controller sends it, with or without the step response (an older controller sends none);
    // delivered in loop(), outside the web server's request handling.
    void simulateAutotuneResult(bool withStepResponse) {
        _autotuneWithStep = withStepResponse;
        _autotunePending = true;
        _autotuneDueMs = millis();
    }
    // The mock accepts any hardware configuration at once, like a controller that needs no restart.
    void sendMachineHardware(const gm::MachineHardwareSettings &settings) {
        if (_machineHardwareCb)
            _machineHardwareCb(machineHardwareHash(settings), true, false);
    }
    void sendPumpSettings(float a, float b, float c, float d, float commutationGain, float convergenceGain, float integralGain,
                          float maxPower, float slipA, float slipB, float slipC, float slipD, float minPower = 0.0f);
    void sendAutotune(uint32_t testTime, uint32_t samples, uint32_t heaterWattage);
    void sendPressureScale(float scale);
    void sendScaleFactors(float, float, uint16_t = 10, float = 0.80f, float = 0.80f) {} // no hardware scale in the mock
    void tare();
    void tareHardwareScale();
    void sendLedControl(const LedChannelCommand *channels, size_t count);

    void send(const gm::Payload &payload);
    void sendBatch(const gm::Payload *payloads, size_t count);

    void onIncompatibleController(IncompatibleCallback cb) { _incompatibleCb = std::move(cb); }
    void onConnectionChanged(ConnectionCallback cb) { _connCb = std::move(cb); }
    void onSendFailed(std::function<void()>) {} // the mocked link never drops a frame
    void onSystemInfo(SystemInfoCallback cb) { _systemInfoCb = std::move(cb); }
    void onSensorData(SensorCallback cb) { _sensorCb = std::move(cb); }
    void onButtonState(ButtonCallback cb) { _buttonCb = std::move(cb); }
    // Sim only: inject a physical button edge as if the controller board reported it: at once while the link is up,
    // otherwise in the controller's start-up report once the link is back (T-69).
    void simulateButton(uint8_t index, bool pressed) {
        if (index >= SWITCH_COUNT)
            return;
        _switch[index] = pressed;
        _switchChanged[index] = true;
        loopSwitches();
    }
    // Sim only (T-69): the brew (0) or steam (1) rocker set to `on`, reported from loop() while the link is up. Kept in
    // sim_data/switches, so that a rocker left on is still on at the simulator's next start, as on the machine. False if
    // that file could not be written.
    bool setSwitch(uint8_t index, bool on);
    // Sim only (T-69): the controller restarts. The link drops at the next loop() and comes back after `downMs`. With
    // `settleMs` the controller's inputs read every rocker off at first and a rocker that is on reads on `settleMs` later:
    // what the machine's controller reported on 2026-12-09 (T-96).
    void simulateControllerRestart(uint32_t downMs, uint32_t settleMs = 0);
    // Sim only (T-89): the controller reports error `code` at the next loop() while the link is up, as its Error message
    // would; 0 (ERROR_CODE_NONE) is the report that clears one.
    void simulateControllerError(int code) {
        _errorCode = code;
        _errorPending = true; // delivered in loop(), outside the web server's request handling
    }
    // Sim only (#470): the boiler's temperature, held there or left to fall back to the setpoint.
    void simulateBoilerTemperature(float temp, bool hold) { _mock.setBoilerTemperature(temp, hold); }
    void simulatePressure(float bar, bool hold) { _mock.setPressure(bar, hold); }
    void onAutotuneResult(AutotuneResultCallback cb) { _autotuneResultCb = std::move(cb); }
    void onVolumetricMeasurement(VolumetricCallback cb) { _volumetricCb = std::move(cb); }
    void onScaleMeasurement(ScaleCallback cb) { _scaleCb = std::move(cb); }
    void onTofMeasurement(TofCallback cb) { _tofCb = std::move(cb); }
    void onSteamLevel(SteamLevelCallback cb) { _steamLevelCb = std::move(cb); } // the single-boiler mock has no level sensors
    void onTankLevel(TankLevelCallback cb) { _tankLevelCb = std::move(cb); }
    void onMachineHardware(MachineHardwareCallback cb) { _machineHardwareCb = std::move(cb); }
    void onError(ErrorCallback cb) { _errorCb = std::move(cb); }

  private:
    // After each link-up the mock reports both rockers, as the controller's DigitalInput reports its first read once the
    // pump's 1 s start-up count is done (L-157).
    static constexpr uint8_t SWITCH_COUNT = 2;
    static constexpr uint32_t SWITCH_REPORT_DELAY_MS = 1200;

    void loopSwitches();
    bool saveSwitches() const;

    MockController _mock;
#ifdef GM_REMOTE_LOG
    SimJ1 _j1;
    std::function<void()> _pumpPassCb;
#endif
    bool _switch[SWITCH_COUNT] = {};
    bool _switchChanged[SWITCH_COUNT] = {};
    bool _switchReportDue = false;
    uint32_t _switchReportAt = 0;
    bool _restartPending = false;
    uint32_t _restartDownMs = 0;
    uint32_t _restartSettleMs = 0;
    uint32_t _settleMs = 0; // of the current start; 0: the first report is the rockers' state
    bool _settleDue = false;
    uint32_t _settleAt = 0;
    bool _down = false;
    uint32_t _downUntil = 0;
    bool _errorPending = false;
    int _errorCode = 0;

    bool _initialized = false;
    bool _connected = false;
    bool _pendingConnect = false;
    bool _autotunePending = false;
    bool _autotuneWithStep = true;
    String _lastBoilerStep;
    uint32_t _autotuneDueMs = 0;

    ConnectionCallback _connCb;
    IncompatibleCallback _incompatibleCb;
    SystemInfoCallback _systemInfoCb;
    SensorCallback _sensorCb;
    ButtonCallback _buttonCb;
    AutotuneResultCallback _autotuneResultCb;
    VolumetricCallback _volumetricCb;
    ScaleCallback _scaleCb;
    TofCallback _tofCb;
    SteamLevelCallback _steamLevelCb;
    TankLevelCallback _tankLevelCb;
    MachineHardwareCallback _machineHardwareCb;
    ErrorCallback _errorCb;
};
