// Simulated controller board: a small thermal + hydraulic model that reacts to
// the boiler/pump/relay commands the display sends and emits sensor telemetry.
#pragma once

#include "GaggiMateComm.h"
#include <cstdint>
#include <functional>

class MockController {
  public:
    using SensorFn = std::function<void(float temp, float temp2, float pressure, float puckFlow, float pumpFlow,
                                        float puckResistance, float pumpPower, float heaterPower, float waterPumped)>;
    using VolumetricFn = std::function<void(float volume)>;
    using TofFn = std::function<void(uint32_t distance)>;

    void begin();
    void update();

    void setBoiler(const BoilerCommand &c);
    void setPump(const PumpCommand &c);
    void setRelay(const RelayCommand &c);
    void tareScale() { weight = pumpedWater = 0.0f; }
    void tareCup() { cupWeight = 0.0f; }
    // Sim only (#470): the boiler at `temp`, held there while `hold`, else left to the model from there.
    void setBoilerTemperature(float temp, bool hold) {
        temperature = temp;
        heldTemp = hold ? temp : 0.0f;
    }
    // Sim only (#86): the pressure reading held at `bar` while `hold`, else left to the model again.
    void setPressure(float bar, bool hold) {
        pressure = bar;
        heldPressure = hold ? bar : -1.0f;
    }

    SensorFn onSensor;
    VolumetricFn onVolumetric;
    VolumetricFn onCupWeight; // a scale under the cup
    TofFn onTof;

  private:
    bool active = false;
    uint32_t lastUpdateMs = 0;
    uint32_t lastSensorMs = 0;
    uint32_t lastTofMs = 0;

    float ambient = 21.0f;
    float temperature = 21.0f;
    float targetTemp = 0.0f; // boiler setpoint (0 = off)
    float heldTemp = 0.0f;   // the boiler stays here while above 0
    float heldPressure = -1.0f; // the pressure stays here while 0 or above

    PumpControlMode pumpMode = PumpControlMode::Power;
    float pumpPower = 0.0f;      // 0..100
    float targetPressure = 0.0f; // bar
    float targetFlow = 0.0f;     // ml/s
    bool brewValveOpen = false;
    bool grinding = false; // the alt relay, which switches the grinder

    float pressure = 0.0f; // bar
    float flow = 0.0f;     // ml/s
    float weight = 0.0f;   // g accumulated on the scale
    float puckWater = 0.0f; // ml since the brew valve opened, the first of which stay in the puck
    float pumpedWater = 0.0f; // ml since the last tare, whichever way it left
    float cupWeight = 0.0f; // g on the scale under the cup
};
