#include "GaggiMateClient.h"

#include <cstdio>
#include <sys/stat.h>

#ifndef GM_SIM_CONTROLLER_VERSION
#define GM_SIM_CONTROLLER_VERSION "sim-3.0"
#endif

namespace {
#ifdef GM_SIM_SCALE // a controller with load cells under the cup
const std::vector<uint32_t> ADDONS = {8};
#else
const std::vector<uint32_t> ADDONS = {};
#endif
const char *const SWITCH_FILE = "sim_data/switches"; // "<brew> <steam>", 1 = on
} // namespace

GaggiMateClient::GaggiMateClient() {
    // Forward the mock's telemetry to whatever the firmware registered.
    _mock.onSensor = [this](float t, float t2, float p, float pf, float mf, float pr, float pp, float hp, float wp) {
        if (_sensorCb)
            _sensorCb(t, t2, p, pf, mf, pr, pp, hp, wp);
    };
    _mock.onVolumetric = [this](float v) {
        if (_volumetricCb)
            _volumetricCb(v);
    };
#ifdef GM_SIM_SCALE
    _mock.onCupWeight = [this](float w) {
        if (_scaleCb)
            _scaleCb(w, w / 2, w / 2, true, true);
    };
#endif
    _mock.onTof = [this](uint32_t d) {
        if (_tofCb)
            _tofCb(d);
    };
    if (FILE *f = std::fopen(SWITCH_FILE, "r")) {
        int brew = 0;
        int steam = 0;
        if (std::fscanf(f, "%d %d", &brew, &steam) == 2) {
            _switch[0] = brew != 0;
            _switch[1] = steam != 0;
        }
        std::fclose(f);
    }
}

bool GaggiMateClient::setSwitch(uint8_t index, bool on) {
    if (index >= SWITCH_COUNT)
        return false;
    if (_switch[index] != on) {
        _switch[index] = on;
        _switchChanged[index] = true;
    }
    return saveSwitches(); // also when unchanged, so that a failed write is tried again
}

bool GaggiMateClient::saveSwitches() const {
    ::mkdir("sim_data", 0755);
    FILE *f = std::fopen(SWITCH_FILE, "w");
    if (f == nullptr)
        return false;
    const bool written = std::fprintf(f, "%d %d\n", _switch[0] ? 1 : 0, _switch[1] ? 1 : 0) > 0;
    return std::fclose(f) == 0 && written;
}

void GaggiMateClient::simulateControllerRestart(uint32_t downMs, uint32_t settleMs) {
    _restartPending = true; // applied in loop(), outside the web server's request handling
    _restartDownMs = downMs;
    _restartSettleMs = settleMs;
}

// The controller sends a switch's state only when it changes, and once after each of its starts. A change while the
// controller starts up is in that first report.
void GaggiMateClient::loopSwitches() {
    if (!_connected || !_buttonCb)
        return;
    if (_switchReportDue) {
        if ((int32_t)(millis() - _switchReportAt) < 0)
            return;
        _switchReportDue = false;
        for (uint8_t i = 0; i < SWITCH_COUNT; i++) {
            _switchChanged[i] = false;
            _buttonCb(i, _settleMs > 0 ? false : _switch[i]);
        }
        _settleDue = _settleMs > 0;
        _settleAt = millis() + _settleMs;
        return;
    }
    if (_settleDue && (int32_t)(millis() - _settleAt) >= 0) {
        _settleDue = false;
        for (uint8_t i = 0; i < SWITCH_COUNT; i++) {
            _switchChanged[i] = false;
            if (_switch[i])
                _buttonCb(i, true);
        }
        return;
    }
    for (uint8_t i = 0; i < SWITCH_COUNT; i++) {
        if (_switchChanged[i]) {
            _switchChanged[i] = false;
            _buttonCb(i, _switch[i]);
        }
    }
}

void GaggiMateClient::init(const String &) { _initialized = true; }

bool GaggiMateClient::connectToServer() {
    if (_connected)
        return true;
    _connected = true;
    _pendingConnect = true; // emit connection + system info from loop()
    return true;
}

void GaggiMateClient::loop() {
#ifdef GM_REMOTE_LOG
    _j1.loop(); // on the device, the client's pump task does this
    if (_pumpPassCb)
        _pumpPassCb();
#endif
    if (_restartPending) {
        _restartPending = false;
        _down = true;
        _downUntil = millis() + _restartDownMs;
        _pendingConnect = false;
        _switchReportDue = false;
        _settleDue = false;
        _settleMs = _restartSettleMs;
        if (_connected) {
            _connected = false;
            if (_connCb)
                _connCb(false);
        }
    }
    if (_down && (int32_t)(millis() - _downUntil) >= 0)
        _down = false;
    if (_pendingConnect) {
        _pendingConnect = false;
        if (_connCb)
            _connCb(true);
        if (_systemInfoCb)
            _systemInfoCb("GaggiMate Sim", GM_SIM_CONTROLLER_VERSION, gm_proto::PROTOCOL_VERSION, true, true, true, true, false,
                          ADDONS);
        _mock.begin();
        _switchReportDue = true;
        _switchReportAt = millis() + SWITCH_REPORT_DELAY_MS;
    }
    loopSwitches();
    if (_errorPending && _connected) {
        _errorPending = false;
        if (_errorCb)
            _errorCb(_errorCode);
    }
    if (_autotunePending && (int32_t)(millis() - _autotuneDueMs) >= 0) {
        _autotunePending = false;
        if (_autotuneResultCb)
            // Plausible Gaggia PID, from the step response the machine's autotune measured (L-167).
            _autotuneResultCb(58.397f, 1.027f, 249.055f, 0.0f, _autotuneWithStep ? 9.0f : 0.0f, _autotuneWithStep ? 4.6f : 0.0f,
                              _autotuneWithStep ? 1.48f : 0.0f);
    }
    if (_connected)
        _mock.update();
}

gm::Payload GaggiMateClient::buildPing() { return {gm::Payload::Ping}; }
gm::Payload GaggiMateClient::buildBoilerControl(uint8_t index, BoilerControlMode mode, float setpoint) {
    gm::Payload p{gm::Payload::Boiler};
    p.boiler = {index, mode, setpoint};
    return p;
}
gm::Payload GaggiMateClient::buildPumpControl(uint8_t index, PumpControlMode mode, float power, float pressure, float flow) {
    gm::Payload p{gm::Payload::Pump};
    p.pump = {index, mode, power, pressure, flow};
    return p;
}
gm::Payload GaggiMateClient::buildRelayControl(uint8_t index, bool open) {
    gm::Payload p{gm::Payload::Relay};
    p.relay = {index, open};
    return p;
}
gm::Payload GaggiMateClient::buildHeaterSettings(float, float, float, float, bool, uint32_t, float, float, float, float, float,
                                                 float) {
    return {gm::Payload::Heater};
}
gm::Payload GaggiMateClient::buildPumpSettings(float, float, float, float, float, float, float, float) {
    return {gm::Payload::PumpSettings};
}
gm::Payload GaggiMateClient::buildAutotune(uint32_t, uint32_t, uint32_t) { return {gm::Payload::Autotune}; }
gm::Payload GaggiMateClient::buildPressureScale(float) { return {gm::Payload::PressureScale}; }
gm::Payload GaggiMateClient::buildTare() { return {gm::Payload::Tare}; }
gm::Payload GaggiMateClient::buildHardwareScaleTare() { return {gm::Payload::HardwareScaleTare}; }
gm::Payload GaggiMateClient::buildLedControl(const LedChannelCommand *, size_t) { return {gm::Payload::Led}; }

void GaggiMateClient::send(const gm::Payload &payload) {
    switch (payload.type) {
    case gm::Payload::Boiler:
        _mock.setBoiler(payload.boiler);
        break;
    case gm::Payload::Pump:
        _mock.setPump(payload.pump);
        break;
    case gm::Payload::Relay:
        _mock.setRelay(payload.relay);
        break;
    case gm::Payload::Tare:
        _mock.tareScale();
        break;
    case gm::Payload::HardwareScaleTare:
        _mock.tareCup();
        break;
    default:
        break; // ping/heater/settings/led have no effect on the model
    }
}

void GaggiMateClient::sendBatch(const gm::Payload *payloads, size_t count) {
    for (size_t i = 0; i < count; i++)
        send(payloads[i]);
}

void GaggiMateClient::sendPing() {}
void GaggiMateClient::sendBoilerControl(uint8_t index, BoilerControlMode mode, float setpoint) {
    send(buildBoilerControl(index, mode, setpoint));
}
void GaggiMateClient::sendPumpControl(uint8_t index, PumpControlMode mode, float power, float pressure, float flow) {
    send(buildPumpControl(index, mode, power, pressure, flow));
}
void GaggiMateClient::sendRelayControl(uint8_t index, bool open) { send(buildRelayControl(index, open)); }
void GaggiMateClient::sendHeaterSettings(float, float, float, float, bool, uint32_t, float, float, float, float boilerDelayS,
                                         float boilerLagS, float boilerRate) {
    char step[48];
    snprintf(step, sizeof(step), "%.3f,%.3f,%.4f", boilerDelayS, boilerLagS, boilerRate);
    _lastBoilerStep = step;
}
void GaggiMateClient::sendPumpSettings(float, float, float, float, float, float, float, float, float, float, float, float,
                                       float) {}
void GaggiMateClient::sendAutotune(uint32_t, uint32_t, uint32_t) {
    _autotunePending = true;
    _autotuneDueMs = millis() + 1500;
}
void GaggiMateClient::sendPressureScale(float) {}
void GaggiMateClient::tare() { _mock.tareScale(); }
void GaggiMateClient::tareHardwareScale() { _mock.tareCup(); }
void GaggiMateClient::sendLedControl(const LedChannelCommand *, size_t) {}
