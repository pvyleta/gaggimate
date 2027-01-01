#ifndef GM_TESTBENCH_PLANT_H
#define GM_TESTBENCH_PLANT_H

#include <algorithm>
#include <cmath>

// The simulated espresso machine behind the test bench's controller: a Gaggia Classic with a vibration pump, a three-way
// valve and a steam wand. Takes what the controller's outputs do, gives what its sensors read. Pure C++, no Arduino:
// test/fork/test_testbench_plant compares it with recordings from the owner's machine (fork/testbench/README.md).
//
// Temperatures are "shown" ones, the scale the recordings use; toProbe() turns one into what the thermocouple reads.
class Plant {
  public:
    enum class Basket { None, Coffee, Blind };

    struct Inputs {
        float heater = 0; // share of the time each output was on since the last step, 0..1
        float pump = 0;
        bool valve = false;
    };

    // What a person or a fault does to the machine.
    float knob = 0; // steam and water wand, 0 shut .. 1 open
    bool tankEmpty = false;
    bool heaterStuck = false; // welded relay: full heat whatever the controller drives
    bool mains = true;
    float grind = 1; // resistance of the coffee against the recorded one

    void setBasket(Basket basket) {
        _basket = basket;
        _filled = _wetFor = _cup = 0;
    }
    Basket basket() const { return _basket; }

    void setTemperature(float shown) {
        _metal = _inlet = _outlet = shown;
        std::fill(_probe, _probe + 3, shown);
        _group = ROOM_C + (shown - ROOM_C) * GROUP_SHARE;
        _excess = 0;
        _bar = 0;
    }

    void step(float dt, const Inputs &in) {
        for (float left = dt; left > 1e-6f; left -= SUBSTEP_S)
            substep(std::min(left, SUBSTEP_S), in);
    }

    float shown() const { return _probe[2]; }
    float probe() const { return toProbe(_probe[2]); }
    float water() const { return _outlet; }
    float bar() const { return _bar; }
    float pumpFlow() const { return _pumpFlow; } // ml/s
    float cup() const { return _cup; }           // g through the basket since it was put in
    float wand() const { return _wand; }         // g through the wand

    // The probe sits on the boiler, which is hotter than the group: nothing at room temperature, 5.8 C from 95 C up.
    static float toProbe(float shown) {
        return shown + PROBE_OFFSET_C * std::clamp((shown - ROOM_C) / (95.0f - ROOM_C), 0.0f, 1.0f);
    }

  private:
    static constexpr float SUBSTEP_S = 0.002f;
    static constexpr float ROOM_C = 25, TANK_C = 23, PROBE_OFFSET_C = 5.8f;

    // Heat. Fitted to the shot and the steaming in the test: about 1 C off (RMS).
    static constexpr float HEATER_W = 1300;
    static constexpr float METAL_J_K = 310, WATER_J_K = 375, METAL_TO_WATER_W_K = 182, PROBE_LAG_S = 17.8f;
    static constexpr float GROUP_J_K = 1290, METAL_TO_GROUP_W_K = 8.3f, GROUP_TO_ROOM_W_K = 2.6f;
    static constexpr float GROUP_SHARE = METAL_TO_GROUP_W_K / (METAL_TO_GROUP_W_K + GROUP_TO_ROOM_W_K);
    static constexpr float HEATED_SHARE = 0.417f; // of the pumped water, the part that takes heat from the boiler
    static constexpr float WATER_J_GK = 4.18f, STEAM_J_G = 2100;

    // Water. Pump: calibrated on 2026-12-30 (pumpModelCoeffs 5.454,2.906). Steam per bar: the steamings of 2026-12-30 (#86).
    static constexpr float PUMP_1_BAR = 5.454f, PUMP_9_BAR = 2.906f;
    static constexpr float BOILER_ML = 110, EXPANSION_PER_K = 0.00075f, ML_PER_BAR = 1;
    static constexpr float RELIEF_BAR = 12, RELIEF_ML_S_BAR = 10, LEAK_ML_S_BAR = 0.002f;
    static constexpr float GROUP_ML_S = 8;                // at 1 bar, empty group or dry coffee
    static constexpr float COFFEE_ML = 52, BLIND_ML = 10; // what the group and basket take before pressure builds
    static constexpr float COFFEE_R_WET = 2.9f, COFFEE_R_DRY = 4.5f, COFFEE_WETTING_S = 6; // bar per ml/s
    static constexpr float WAND_ML_S = 5;                                                  // at 1 bar, fully open
    static constexpr float STEAM_G_S_BAR = 0.14f, STEAM_DROP_BAR = 3.5f;                   // per absolute bar; line drop per g/s

    Basket _basket = Basket::Coffee;
    float _metal = ROOM_C, _inlet = ROOM_C, _outlet = ROOM_C, _group = ROOM_C, _probe[3] = {ROOM_C, ROOM_C, ROOM_C};
    float _excess = 0; // ml of water beyond what the boiler holds without pressure; negative: room for steam
    float _bar = 0, _vapour = 0, _pumpFlow = 0, _filled = 0, _wetFor = 0, _cup = 0, _wand = 0;

    static float saturationBar(float celsius) { // above atmosphere
        return std::max(0.0f, std::pow(10.0f, 8.14019f - 1810.94f / (244.485f + celsius)) / 750.06f - 1.0f);
    }

    float basketFlow(float dt, bool valve) {
        if (!valve) { // the three-way valve empties the group
            _filled = _wetFor = 0;
            return 0;
        }
        const float open = GROUP_ML_S * std::sqrt(_bar);
        if (_basket == Basket::None) {
            _cup += open * dt;
            return open;
        }
        if (_filled < (_basket == Basket::Coffee ? COFFEE_ML : BLIND_ML)) {
            _filled += open * dt;
            return open;
        }
        if (_basket == Basket::Blind)
            return 0;
        _wetFor += dt;
        const float flow = _bar / (grind * (COFFEE_R_WET + COFFEE_R_DRY * std::exp(-_wetFor / COFFEE_WETTING_S)));
        _cup += flow * dt;
        return flow;
    }

    void substep(float dt, const Inputs &in) {
        const float pump = mains && !tankEmpty ? in.pump : 0;
        _pumpFlow = pump * std::max(0.0f, PUMP_1_BAR - (PUMP_1_BAR - PUMP_9_BAR) * (_bar - 1) / 8);
        const float basket = basketFlow(dt, in.valve && mains);

        const bool boiling = _outlet > 100 && _excess <= 0;
        const float steam = boiling ? STEAM_G_S_BAR * knob * (_bar + 1) : 0;
        const float hotWater = boiling ? 0 : WAND_ML_S * knob * std::sqrt(_bar);
        _wand += (steam + hotWater) * dt;

        const float before = _inlet + _outlet;
        const float drawn = std::max(_pumpFlow, 0.0f) * HEATED_SHARE * WATER_J_GK;
        const float toInlet = METAL_TO_WATER_W_K / 2 * (_metal - _inlet), toOutlet = METAL_TO_WATER_W_K / 2 * (_metal - _outlet);
        const float heat = mains ? HEATER_W * (heaterStuck ? 1.0f : in.heater) : 0;
        const float toGroup = METAL_TO_GROUP_W_K * (_metal - _group);
        _inlet += dt * (drawn * (TANK_C - _inlet) + toInlet - steam * STEAM_J_G / 2) / (WATER_J_K / 2);
        _outlet += dt * (drawn * (_inlet - _outlet) + toOutlet - steam * STEAM_J_G / 2) / (WATER_J_K / 2);
        _metal += dt * (heat - toInlet - toOutlet - toGroup) / METAL_J_K;
        _group += dt * (toGroup - GROUP_TO_ROOM_W_K * (_group - ROOM_C)) / GROUP_J_K;
        float input = _metal;
        for (float &stage : _probe) {
            stage += dt * (input - stage) / (PROBE_LAG_S / 3);
            input = stage;
        }

        const float relief = std::max(0.0f, _bar - RELIEF_BAR) * RELIEF_ML_S_BAR + _bar * LEAK_ML_S_BAR;
        const float swelling = (_inlet + _outlet - before) / 2 * BOILER_ML * EXPANSION_PER_K;
        _excess += swelling + dt * (_pumpFlow - basket - steam - hotWater - relief);
        // A boiler below boiling point draws air or stays full: no room forms in it.
        if (_outlet <= 100)
            _excess = std::max(_excess, 0.0f);
        const float vapour = _outlet > 100 ? std::max(0.0f, saturationBar(toProbe(_outlet)) - STEAM_DROP_BAR * steam) : 0;
        _vapour += dt * (vapour - _vapour) / 1.0f;
        _bar = std::max(_excess / ML_PER_BAR, _outlet > 100 ? _vapour : 0.0f);
    }
};

#endif // GM_TESTBENCH_PLANT_H
