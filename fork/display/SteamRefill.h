#ifndef STEAM_REFILL_H
#define STEAM_REFILL_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// In Steam the pump puts back the water that leaves the boiler: from the moment the wand's knob opens until it is shut, at
// the rate at which steam leaves (the owner's rule, #86). Upstream runs the pump at one small flow, and only while the
// pressure reads below the fixed Steam Pump Cutoff setting (2 bar by default).
//
// The knob shows in the pressure: opening it takes most of a bar or more off within a second or two, and shutting it puts as
// much back, many times faster than the heater moves the pressure. A knob turned gently makes no such step. So a pressure
// that sinks clearly below what the boiler held counts as open too, and one whose heat balance leaves no steam as shut.
//
// The rate comes from the heat. Steam takes heat along, so it is what the heater puts in, less the boiler's loss, less what
// warms the fresh water, plus what the boiler gives up as it cools; the pressure tells how fast its steam cools. That is the
// pressure drop with the heater's share put right.
//
// The heater does not always deliver what it is asked for: the owner's got no power for up to a minute at a time (#649), and
// the balance then reads far too much steam. Two things catch that. With the knob shut the boiler's temperature shows whether
// the heat arrives; if it does not, the balance leaves the heater out until steam could no longer explain the pressure.
// And the steam through one opening is in proportion to the absolute pressure, so the rate per bar only climbs slowly unless
// the knob is opened further.
//
// All of this is an estimate, so the flow stays between a quarter and twice the setting's. The pump's pressure limit follows
// the pressure down to a little above the steam pressure at the target: a boiler that fills up climbs to the limit and the
// pump stops there. Pure, no Arduino: test/fork/test_steam_refill.
namespace steam_refill {

// The pressure step that a knob makes, and the time it may take. On the owner's machine (2026-12-30) opening took off 1.0 and
// 1.4 bar in one second and shutting put 0.8 and 1.6 bar back; with the knob untouched the pressure moved by at most
// 0.5 bar in two seconds.
constexpr float STEP_BAR = 0.6f;
constexpr uint32_t STEP_MS = 2000;
// A fall this far below what the boiler held opens too, however slow the hand.
constexpr float DROP_BAR = 0.3f;
// How fast the pressure held at rest follows a falling reading, bar per second.
constexpr float FOLLOW_BAR_PER_S = 0.02f;
// How far the pump's limit stays above the pressure, and above the steam pressure at the target: the heater can lift the
// pressure over that with the knob open, and the controller fades the pump out just under its limit.
constexpr float HEADROOM_BAR = 1.5f;
// About the saturation pressure at 160 C: more than any steam target asks for, and the most a wild setting can.
constexpr float MAX_STEAM_BAR = 5.1f;

// The heat balance of the owner's boiler: a 1300 W heater that lifts it by 1.38 C a second, and its loss to the room.
constexpr float HEATER_KW = 1.3f;
constexpr float BOILER_KJ_PER_C = 0.94f;
constexpr float LOSS_KW = 0.2f;
constexpr float EVAPORATION_KJ_PER_G = 2.14f;
constexpr float WATER_KJ_PER_G_C = 0.00419f;
constexpr float TANK_C = 20.0f;
// This much heat missing with the knob shut means that the heater gets no power.
constexpr float MISSING_KW = 0.3f;

// The flow stays within these multiples of the setting's. Above the steam pressure at the target the boiler is still full
// and water leaves with the steam: there the setting's flow is the most, so that the pump does not push cold water on into
// the milk.
constexpr float LEAST_FLOW = 0.25f;
constexpr float MOST_FLOW = 2.0f;
constexpr float MOST_FLOW_FULL = 1.0f;
// How the steam per bar follows its estimate through a knob that nobody opened further: down over some seconds, because the
// boiler can throw the pressure up by half a bar for a moment while steam leaves (2026-12-30), and up by this much a second.
constexpr float DOWN_S = 3.0f;
constexpr float UP_PER_S = 0.006f;
constexpr float LEAST_STEAM_PER_BAR = 0.01f;
// Less steam than this for SHUT_MS means that the knob is shut.
constexpr float NO_STEAM_G_PER_S = 0.05f;
constexpr uint32_t SHUT_MS = 5000;

// Slopes are taken over this window.
constexpr uint32_t WINDOW_MS = 5000;
constexpr uint32_t SAMPLE_MS = 250;

// Saturation pressure of water in bar above the air, 0 at 100 C and below. Antoine's equation with the constants for 99 to
// 374 C, within 1 % of the steam tables from 100 to 180 C.
inline float saturationBar(float tempC) {
    if (!(tempC > 100.0f))
        return 0.0f;
    const float mmHg = std::pow(10.0f, 8.14019f - 1810.94f / (244.485f + tempC));
    return std::max(0.0f, mmHg * 0.00133322f - 1.01325f);
}

// The temperature of steam at this pressure above the air: the inverse of saturationBar.
inline float saturationC(float bar) {
    return 1810.94f / (8.14019f - std::log10((std::max(0.0f, bar) + 1.01325f) / 0.00133322f)) - 244.485f;
}

// The pressure of steam to expect at this target.
inline float steamBar(float steamTargetC) { return std::min(saturationBar(steamTargetC), MAX_STEAM_BAR); }

struct Readings {
    float pressureBar;
    float tempC;         // the boiler's temperature as shown
    float heaterPercent; // what the heater was asked for
    float pumpMlPerS;    // what the pump delivers now
};

struct Settings {
    float steamTargetC;
    float cutoffBar;  // Steam Pump Cutoff; 0 means no limit
    float flowMlPerS; // Steam Pump Assist
};

struct Pump {
    float flowMlPerS;
    float limitBar;
};

class Tracker {
  public:
    // Outside Steam: the next steaming starts from what it finds.
    void reset() { *this = Tracker(); }

    // The steam pump's flow and pressure limit. Call it on every pass of the control loop while the steam pump is armed.
    Pump update(const Readings &now, const Settings &set, uint32_t nowMs) {
        const Pump atRest = {set.flowMlPerS, set.cutoffBar}; // upstream's rule
        if (!(set.cutoffBar > 0.0f)) {
            reset();
            return atRest;
        }
        if (!std::isfinite(now.pressureBar + now.tempC + now.heaterPercent + now.pumpMlPerS))
            return open ? pump : atRest; // no reading: carry on
        const float dt = started ? std::min(static_cast<float>(nowMs - lastMs) / 1000.0f, 1.0f) : 0.0f;
        if (!started)
            resting = now.pressureBar;
        started = true;
        lastMs = nowMs;
        addSample(now, nowMs);

        const float steam = steamBar(set.steamTargetC);
        const float moved = step(now.pressureBar, nowMs);
        if (!open) {
            resting = std::max(now.pressureBar, resting - FOLLOW_BAR_PER_S * dt);
            if (windowFull())
                heatArrives = heatShort() < MISSING_KW;
            if (moved <= -STEP_BAR || now.pressureBar < std::min(resting, steam) - DROP_BAR) {
                open = true;
                limitBar = std::min(now.pressureBar + HEADROOM_BAR, resting);
                opened(nowMs);
            }
        } else if (moved <= -STEP_BAR) {
            opened(nowMs); // further
        } else if (moved >= STEP_BAR) {
            shut(now.pressureBar);
        }
        if (open)
            follow(now.pressureBar, dt, nowMs);
        if (!open)
            return atRest;

        const float most = set.flowMlPerS * (now.pressureBar > steam ? MOST_FLOW_FULL : MOST_FLOW);
        // In steps, as every change is a message to the controller
        pump.flowMlPerS = std::clamp(rounded(steamGPerS(now.pressureBar), 0.05f), set.flowMlPerS * LEAST_FLOW, most);
        limitBar = std::max(steam + HEADROOM_BAR, std::min(limitBar, now.pressureBar + HEADROOM_BAR));
        pump.limitBar = std::max(rounded(limitBar, 0.1f), set.cutoffBar);
        return pump;
    }

    bool isOpen() const { return open; }
    bool isHeatArriving() const { return heatArrives; }
    // The steam that leaves at this pressure through the knob as it stands.
    float steamGPerS(float pressureBar) const { return perBar * (std::max(0.0f, pressureBar) + 1.01325f); }

  private:
    static constexpr float UNKNOWN = 1.0f; // g/s per bar, far more than any wand lets out

    struct Sample {
        uint32_t ms;
        float pressureBar, steamC, tempC, heater, pumpMlPerS;
    };
    struct {
        std::array<Sample, WINDOW_MS / SAMPLE_MS + 2> at;
        size_t first = 0, count = 0;
        const Sample &operator[](size_t i) const { return at[(first + i) % at.size()]; }
    } samples;

    bool started = false;
    bool open = false;
    bool heatArrives = true;
    float resting = 0.0f;   // the pressure the shut boiler held
    float perBar = UNKNOWN; // steam in g/s per bar of absolute pressure: how far the knob is open
    float limitBar = 0.0f;
    Pump pump = {0.0f, 0.0f};
    uint32_t lastMs = 0;
    uint32_t steamSeenMs = 0;

    static float rounded(float value, float step) { return std::round(value / step) * step; }

    void addSample(const Readings &r, uint32_t nowMs) {
        if (samples.count > 0 && nowMs - samples[samples.count - 1].ms < SAMPLE_MS)
            return;
        while (samples.count > 0 && (samples.count == samples.at.size() || nowMs - samples[0].ms > WINDOW_MS)) {
            samples.first = (samples.first + 1) % samples.at.size();
            samples.count--;
        }
        samples.at[(samples.first + samples.count) % samples.at.size()] = {
            nowMs,       r.pressureBar, saturationC(r.pressureBar), r.tempC, std::clamp(r.heaterPercent / 100.0f, 0.0f, 1.0f),
            r.pumpMlPerS};
        samples.count++;
    }

    // Enough of the window for a slope.
    bool windowFull() const { return samples.count > 0 && samples[samples.count - 1].ms - samples[0].ms >= WINDOW_MS / 2; }

    // How far the pressure has moved within STEP_MS: the larger of the climb from the lowest and the fall from the highest.
    float step(float bar, uint32_t nowMs) const {
        float low = bar, high = bar;
        for (size_t i = 0; i < samples.count; i++) {
            if (nowMs - samples[i].ms > STEP_MS)
                continue;
            low = std::min(low, samples[i].pressureBar);
            high = std::max(high, samples[i].pressureBar);
        }
        return bar - low > high - bar ? bar - low : bar - high;
    }

    float mean(float Sample::*field) const {
        float sum = 0.0f;
        for (size_t i = 0; i < samples.count; i++)
            sum += samples[i].*field;
        return sum / static_cast<float>(samples.count);
    }

    // Least squares, per second.
    float slope(float Sample::*field) const {
        const float meanY = mean(field);
        float meanT = 0.0f, xy = 0.0f, xx = 0.0f;
        for (size_t i = 0; i < samples.count; i++)
            meanT += static_cast<float>(samples[i].ms - samples[0].ms) / 1000.0f;
        meanT /= static_cast<float>(samples.count);
        for (size_t i = 0; i < samples.count; i++) {
            const float t = static_cast<float>(samples[i].ms - samples[0].ms) / 1000.0f - meanT;
            xy += t * (samples[i].*field - meanY);
            xx += t * t;
        }
        return xx > 0.0f ? xy / xx : 0.0f;
    }

    // With the knob shut: the heat that was asked for and did not warm the boiler.
    float heatShort() const { return HEATER_KW * mean(&Sample::heater) - LOSS_KW - BOILER_KJ_PER_C * slope(&Sample::tempC); }

    // The steam that explains the heat, g/s.
    float balance(bool heated) const {
        const float heater = heated ? HEATER_KW * mean(&Sample::heater) : 0.0f;
        const float fresh = mean(&Sample::pumpMlPerS) * WATER_KJ_PER_G_C * (mean(&Sample::steamC) - TANK_C);
        return (heater - LOSS_KW - fresh - BOILER_KJ_PER_C * slope(&Sample::steamC)) / EVAPORATION_KJ_PER_G;
    }

    // The knob was opened, or opened further: what came before says nothing about the steam that leaves now.
    void opened(uint32_t nowMs) {
        samples.count = 0;
        perBar = UNKNOWN;
        steamSeenMs = nowMs;
    }

    void shut(float bar) {
        open = false;
        resting = bar;
    }

    void follow(float bar, float dt, uint32_t nowMs) {
        if (!windowFull())
            return;
        float steam = balance(heatArrives);
        if (!heatArrives && steam < 0.0f) { // no boiler makes steam out of nothing: the heater is back
            heatArrives = true;
            steam = balance(true);
            perBar = UNKNOWN;
        }
        if (steam > NO_STEAM_G_PER_S)
            steamSeenMs = nowMs;
        else if (nowMs - steamSeenMs >= SHUT_MS) {
            shut(bar);
            return;
        }
        const float seen = std::max(LEAST_STEAM_PER_BAR, steam / (std::max(0.0f, bar) + 1.01325f));
        if (perBar >= UNKNOWN)
            perBar = seen;
        else if (seen < perBar)
            perBar += (seen - perBar) * std::min(1.0f, dt / DOWN_S);
        else
            perBar = std::min(seen, perBar + UP_PER_S * dt);
    }
};

} // namespace steam_refill

#endif // STEAM_REFILL_H
