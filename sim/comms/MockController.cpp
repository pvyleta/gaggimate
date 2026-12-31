#include "MockController.h"

#include <Arduino.h>
#include <algorithm>
#include <cmath>

#ifndef GM_SIM_HEATING_SPEED
#define GM_SIM_HEATING_SPEED 1.0f // times the usual speed
#endif

namespace {
constexpr float PUCK_ABSORBS_ML = 8.0f;
constexpr float WET_PUCK_MAX_FLOW = 1.6f; // ml/s through a wet puck, about a 36 g shot in 25 s
} // namespace

void MockController::begin() {
    active = true;
    lastUpdateMs = millis();
}

void MockController::setBoiler(const BoilerCommand &c) {
    if (c.mode == BoilerControlMode::Temperature && c.index == 0)
        targetTemp = c.setpoint;
}

void MockController::setPump(const PumpCommand &c) {
    pumpMode = c.mode;
    pumpPower = c.power;
    targetPressure = c.pressure;
    targetFlow = c.flow;
}

void MockController::setRelay(const RelayCommand &c) {
    if (c.index == 1)
        grinding = c.open;
    if (c.index != 0)
        return;
    if (c.open && !brewValveOpen)
        puckWater = 0.0f;
    brewValveOpen = c.open;
}

void MockController::update() {
    if (!active)
        return;
    uint32_t now = millis();
    float dt = (now - lastUpdateMs) / 1000.0f;
    if (dt <= 0.0f)
        return;
    if (dt > 0.5f)
        dt = 0.5f; // clamp scheduling gaps so the model can't jump
    lastUpdateMs = now;

    // First-order approach to the boiler setpoint (or back to ambient when off).
    const float tau = targetTemp > 0.0f ? 12.0f / GM_SIM_HEATING_SPEED : 90.0f;
    const float dest = targetTemp > 0.0f ? targetTemp : ambient;
    const float gain = (dest - temperature) * (1.0f - expf(-dt / tau));
    temperature = heldTemp > 0.0f ? heldTemp : temperature + gain;

    // The pump is "active" when the display asks for any drive.
    const bool pumpActive = pumpPower > 1.0f || targetPressure > 0.1f || targetFlow > 0.1f;
    float pDest = 0.0f, fDest = 0.0f;
    if (pumpActive) {
        if (pumpMode == PumpControlMode::Pressure) {
            pDest = targetPressure;
            fDest = std::max(0.5f, 4.0f - targetPressure * 0.3f);
        } else if (pumpMode == PumpControlMode::Flow) {
            fDest = targetFlow;
            pDest = std::min(11.0f, targetFlow * 4.0f);
        } else {                                                          // power
            pDest = pumpPower / 100.0f * (brewValveOpen ? 10.0f : 12.0f); // closed valve: deadhead up to the OPV
            fDest = std::max(0.3f, pumpPower / 40.0f);
        }
        // A wet puck holds the flow back, as a real one does: without it a flow profile fills a cup in a few seconds,
        // shorter than the shortest shot that counts (after_shot::kMinShotMs), and nothing follows the shot.
        if (brewValveOpen && puckWater > PUCK_ABSORBS_ML)
            fDest = std::min(fDest, WET_PUCK_MAX_FLOW);
    }
    if (heldPressure >= 0.0f)
        pressure = heldPressure;
    else
        pressure += (pDest - pressure) * (1.0f - expf(-dt / 0.4f));
    flow += (fDest - flow) * (1.0f - expf(-dt / 0.4f));

    pumpedWater += flow * dt;
    // Water reaches the cup (scale) only with the brew valve open.
    if (brewValveOpen && flow > 0.05f) {
        weight += flow * dt; // ~1 ml ≈ 1 g
        puckWater += flow * dt;
        if (puckWater > PUCK_ABSORBS_ML)
            cupWeight += flow * dt;
    }

    if (grinding)
        cupWeight += 1.5f * dt; // a grinder over the same scale

    if (now - lastSensorMs >= 100) {
        lastSensorMs = now;
        const float puckResistance = flow > 0.05f ? pressure / flow : 0.0f;
        if (onSensor)
            onSensor(temperature, temperature + 40.0f, pressure, flow, flow, puckResistance, pumpPower,
                     constrain(gain * 100.0, 0.0f, 100.0f), pumpedWater);
        if (onVolumetric)
            onVolumetric(weight);
        if (onCupWeight)
            onCupWeight(cupWeight);
    }
    if (now - lastTofMs >= 1000) {
        lastTofMs = now;
        if (onTof)
            onTof(40); // mm to the water surface — a comfortably full tank
    }
}
