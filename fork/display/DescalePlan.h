#ifndef DESCALE_PLAN_H
#define DESCALE_PLAN_H

#include <cmath>
#include <cstdint>
#include <vector>

// The drinks UI's descale (Petr, 2026-12-25): the steam wand opened once, one tank of descaler less a reserve pumped
// through the wand in portions with soaks between, then, after the tank is rinsed and refilled, one tank of water, with
// pauses for the pump. The
// reserve keeps the pump from running the tank dry; the pumped amount is the controller's estimate, so it is checked
// once with a jug.
namespace descale_plan {

constexpr float kPortionMl = 300.0f;  // as upstream's descale flushes
constexpr float kReserve = 0.15f;     // of the tank, left in it
constexpr float kPortionMaxS = 60.0f; // a portion's time limit, should the pumped estimate stay short
constexpr float kSoakS = 200.0f;      // under the 300 s limit of one phase, as upstream's waits
constexpr float kPumpRest = 0.5f;     // the pump is rated for 2 minutes on, 1 minute off: after each portion of the rinse it
                                      // rests for half the portion's time limit
constexpr int kDefaultTankMl = 2000;
constexpr int kMinTankMl = 500;
constexpr int kMaxTankMl = 5000;

enum class Kind : uint8_t { Portion, Soak };

struct Step {
    Kind kind;
    float ml;      // a portion's water; 0 for a soak
    float seconds; // its time limit
    int number;    // 1-based among its kind
    int of;        // how many of its kind
};

#ifdef GAGGIMATE_SIM
// The simulator's tests shorten the soaks (POST /sim/descale?soak=s); 0 keeps them.
inline float &simSoakSeconds() {
    static float s = 0.0f;
    return s;
}
#endif

inline float soakSeconds() {
#ifdef GAGGIMATE_SIM
    if (simSoakSeconds() > 0.0f)
        return simSoakSeconds();
#endif
    return kSoakS;
}

inline int clampTank(int tankMl) { return tankMl < kMinTankMl ? kMinTankMl : tankMl > kMaxTankMl ? kMaxTankMl : tankMl; }

// What goes through the wand from one tank: all of it but the reserve, rounded down to 10 ml.
inline float usableMl(int tankMl) { return std::floor(clampTank(tankMl) * (1.0f - kReserve) / 10.0f) * 10.0f; }

// Portions of 300 ml, the last one the rest; a rest under 100 ml joins the one before.
inline std::vector<float> portions(int tankMl) {
    std::vector<float> out;
    float left = usableMl(tankMl);
    while (left > 0.0f) {
        const float ml = left - kPortionMl < 100.0f ? left : kPortionMl;
        out.push_back(ml);
        left -= ml;
    }
    return out;
}

// The descaler: portions with a soak after each but the last.
inline std::vector<Step> descaleSteps(int tankMl) {
    const std::vector<float> p = portions(tankMl);
    const int n = static_cast<int>(p.size());
    std::vector<Step> out;
    for (int i = 0; i < n; i++) {
        out.push_back(Step{Kind::Portion, p[i], kPortionMaxS * p[i] / kPortionMl + 0.5f, i + 1, n});
        if (i + 1 < n)
            out.push_back(Step{Kind::Soak, 0.0f, soakSeconds(), i + 1, n - 1});
    }
    return out;
}

// The rinse: the same portions, with a rest for the pump after each but the last.
inline std::vector<Step> rinseSteps(int tankMl) {
    const std::vector<float> p = portions(tankMl);
    const int n = static_cast<int>(p.size());
    std::vector<Step> out;
    for (int i = 0; i < n; i++) {
        const float limit = kPortionMaxS * p[i] / kPortionMl + 0.5f;
        out.push_back(Step{Kind::Portion, p[i], limit, i + 1, n});
        if (i + 1 < n)
            out.push_back(Step{Kind::Soak, 0.0f, std::fmin(std::ceil(limit * kPumpRest), soakSeconds()), i + 1, n - 1});
    }
    return out;
}

} // namespace descale_plan

#endif // DESCALE_PLAN_H
