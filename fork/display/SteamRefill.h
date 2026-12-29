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
// pressure MARGIN_C below it, and never less than the setting. The margin keeps the pump off with the wand shut, where the
// water is somewhat cooler than the reading says. A boiler still full of water after a shot reads far above any of this
// (the pump's own pressure, held in), and gets nothing until the wand has let water out.
//
// A wrong margin cannot overfill: once the boiler is full the pressure climbs to the limit and the controller stops the
// pump there, as it does at the setting. Pure, no Arduino: test/fork/test_steam_refill.
namespace steam_refill {

// How far below the boiler reading the water may be before the pump starts. Provisional until a steaming is recorded on
// the machine (#86).
constexpr float MARGIN_C = 10.0f;
// The boiler's cut-off is 170 C, so no reading that counts asks for more than the saturation pressure at 160 C.
constexpr float MAX_LIMIT_BAR = 5.1f;

// Saturation pressure of water in bar above the air, 0 at 100 C and below. Antoine's equation with the constants for 99 to
// 374 C, within 1 % of the steam tables from 100 to 180 C.
inline float saturationBar(float tempC) {
    if (!(tempC > 100.0f))
        return 0.0f;
    const float mmHg = std::pow(10.0f, 8.14019f - 1810.94f / (244.485f + tempC));
    return std::max(0.0f, mmHg * 0.00133322f - 1.01325f);
}

// The pressure limit of the steam pump for a boiler reading (the shown temperature) and the cutoff setting. A setting of 0
// means no limit, as upstream reads it, and stays that.
inline float pumpLimit(float boilerC, float cutoffBar) {
    if (!(cutoffBar > 0.0f))
        return cutoffBar;
    const float follows = std::min(saturationBar(boilerC - MARGIN_C), MAX_LIMIT_BAR);
    return follows > cutoffBar ? follows : cutoffBar; // a reading that is not a number keeps the setting
}

} // namespace steam_refill

#endif // STEAM_REFILL_H
