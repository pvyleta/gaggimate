#ifndef STEAM_REFILL_H
#define STEAM_REFILL_H

#include <algorithm>
#include <cmath>

// In Steam the pump puts back the water that leaves the boiler as steam: it runs at a small flow while the pressure reads
// below a limit. Upstream's limit is the fixed Steam Pump Cutoff setting (2 bar by default), so a wand opened only partly,
// which leaves the boiler above that, gets no water at all.
//
// A closed boiler that holds steam sits at the saturation pressure of its water. Steam leaving through the wand takes the
// pressure below that at once, long before the boiler reading moves. So here the limit follows the reading: the saturation
// pressure a margin below the shown temperature, and never less than the setting. The margin keeps the pump off with the
// wand shut, where the water may be cooler than the shown temperature says.
//
// The margin is the Temperature Offset setting plus BASE_MARGIN_C, the owner's choice so that it fits other machines and
// other offsets (#86). The offset is the boiler-to-group-head loss at brew temperature (ScaledTempOffset.h), and in Steam
// the shown temperature already has it taken off whole. So it is no measure of how far the sensor sits from the boiler's
// water: it stands in for one, giving a machine with a larger offset more room. A boiler still full of water after a shot
// reads far above any of this (the pump's own pressure, held in), and gets nothing until the wand has let water out.
//
// A wrong margin cannot overfill: once the boiler is full the pressure climbs to the limit and the controller stops the
// pump there, as it does at the setting. Pure, no Arduino: test/fork/test_steam_refill.
namespace steam_refill {

// The margin's part that does not come from the Temperature Offset. Provisional until a steaming is recorded on the
// machine (#86).
constexpr float BASE_MARGIN_C = 2.0f;
// About the saturation pressure at 160 C: more than any steam target asks for, and the most a wild reading can.
constexpr float MAX_LIMIT_BAR = 5.1f;

// How far below the shown temperature the water may be before the pump starts. A negative offset counts as none.
inline float marginC(float offsetC) { return BASE_MARGIN_C + (offsetC > 0.0f ? offsetC : 0.0f); }

// Saturation pressure of water in bar above the air, 0 at 100 C and below. Antoine's equation with the constants for 99 to
// 374 C, within 1 % of the steam tables from 100 to 180 C.
inline float saturationBar(float tempC) {
    if (!(tempC > 100.0f))
        return 0.0f;
    const float mmHg = std::pow(10.0f, 8.14019f - 1810.94f / (244.485f + tempC));
    return std::max(0.0f, mmHg * 0.00133322f - 1.01325f);
}

// The pressure limit of the steam pump for the shown boiler temperature, the cutoff setting and the Temperature Offset
// setting. A cutoff of 0 means no limit, as upstream reads it, and stays that.
inline float pumpLimit(float shownC, float cutoffBar, float offsetC) {
    if (!(cutoffBar > 0.0f))
        return cutoffBar;
    const float follows = std::min(saturationBar(shownC - marginC(offsetC)), MAX_LIMIT_BAR);
    return follows > cutoffBar ? follows : cutoffBar; // a reading that is not a number keeps the setting
}

} // namespace steam_refill

#endif // STEAM_REFILL_H
