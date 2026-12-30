#ifndef STEAM_REFILL_H
#define STEAM_REFILL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// In Steam the pump puts back the water that leaves the boiler as steam: it runs at a small flow while the pressure reads
// below a limit. Upstream's limit is the fixed Steam Pump Cutoff setting (2 bar by default), and a wand in use holds the
// boiler above that (about 3.3 bar on the owner's machine), so nothing is put back.
//
// Here the pump starts when the pressure starts to fall, and runs until it is back where it was (the owner's rule, #86):
// with the wand shut a boiler at steam temperature holds its pressure, so a pressure that falls means that steam, and
// with it water, has left. The tracker follows the pressure the boiler holds at rest. Once the reading is DROP_BAR below
// that, the pump's limit goes up from the setting to the resting pressure, and it goes back to the setting when the
// reading is there again.
//
// The resting pressure counts for no more than the saturation pressure at the steam target. A boiler still full of water
// after a shot reads far above it (the pump's own pressure, held in), which says nothing about steam, and the pump is
// never asked to push a steam boiler higher than its own steam would. A fall that is slow, as when the boiler settles
// after heating up, is followed and starts nothing.
//
// A start by mistake cannot overfill: once the boiler is full the pressure climbs past the resting value at once and the
// pump stops, in the state every shot leaves the boiler in. Pure, no Arduino: test/fork/test_steam_refill.
namespace steam_refill {

// The fall below the resting pressure that starts the pump. Provisional until a steaming is recorded on the machine (#86).
constexpr float DROP_BAR = 0.3f;
// How close to the resting pressure the reading must come back for the pump to stop: the controller fades the pump out
// just under its limit, so the reading may never reach it.
constexpr float BACK_BAR = 0.05f;
// How fast the resting pressure follows a falling reading, bar per second. A wand takes the pressure down many times
// faster; the heater's own cycling and a boiler that settles are slower. Provisional (#86).
constexpr float FOLLOW_BAR_PER_S = 0.02f;
// About the saturation pressure at 160 C: more than any steam target asks for, and the most a wild setting can.
constexpr float MAX_LIMIT_BAR = 5.1f;

// Saturation pressure of water in bar above the air, 0 at 100 C and below. Antoine's equation with the constants for 99 to
// 374 C, within 1 % of the steam tables from 100 to 180 C.
inline float saturationBar(float tempC) {
    if (!(tempC > 100.0f))
        return 0.0f;
    const float mmHg = std::pow(10.0f, 8.14019f - 1810.94f / (244.485f + tempC));
    return std::max(0.0f, mmHg * 0.00133322f - 1.01325f);
}

// The most the resting pressure counts for at this steam target.
inline float ceilingBar(float steamTargetC) { return std::min(saturationBar(steamTargetC), MAX_LIMIT_BAR); }

class Tracker {
  public:
    // Outside Steam: the next steaming starts from the pressure it finds.
    void reset() {
        started = false;
        feeding = false;
    }

    // The pressure limit of the steam pump. Call it on every pass of the control loop while the steam pump is armed.
    // pressureBar is the boiler's reading, steamTargetC the steam target and cutoffBar the Steam Pump Cutoff setting. A
    // cutoff of 0 means no limit, as upstream reads it, and stays that.
    float limit(float pressureBar, float steamTargetC, float cutoffBar, uint32_t nowMs) {
        if (!(cutoffBar > 0.0f)) {
            reset();
            return cutoffBar;
        }
        if (!std::isfinite(pressureBar))
            return cutoffBar; // no reading: the setting alone, and the tracker keeps what it knew
        if (!started) {
            started = true;
            feeding = false;
            resting = pressureBar;
            lastMs = nowMs;
        }
        const float dt = std::min(static_cast<float>(nowMs - lastMs) / 1000.0f, 1.0f); // a stalled loop is no free fall
        lastMs = nowMs;
        if (!feeding)
            resting = std::max(pressureBar, resting - FOLLOW_BAR_PER_S * dt);

        const float goal = std::min(resting, ceilingBar(steamTargetC));
        if (feeding)
            feeding = pressureBar < goal - BACK_BAR;
        else
            feeding = pressureBar < goal - DROP_BAR;
        return feeding && goal > cutoffBar ? goal : cutoffBar;
    }

    bool isFeeding() const { return feeding; }
    float restingBar() const { return resting; }

  private:
    bool started = false;
    bool feeding = false; // the pump is putting water back
    float resting = 0.0f; // the pressure the boiler held before the fall
    uint32_t lastMs = 0;
};

} // namespace steam_refill

#endif // STEAM_REFILL_H
