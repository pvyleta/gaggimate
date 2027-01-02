#ifndef GUARD_VIEW_H
#define GUARD_VIEW_H

#include <cmath>
#include <cstdint>
#include <cstdio>

// The module's check of the boiler temperature before a shot, and its cooling through the steam wand (#470,
// fork/display/BrewGuard.h), as the drinks screens need it. Without GM_BREW_GUARD nothing is held, nothing asks and
// nothing cools.
namespace guard_view {

struct GuardView {
    bool tooHot = false;         // no shot starts until the boiler falls to the limit
    float limit = 0.0f;          // C, shown temperature
    int32_t secondsToLimit = -1; // -1 unknown
    bool offTarget = false;      // a shot asks first
    bool nearTarget = true;      // near enough to the shot's temperature to brew, also where no warning is set to ask
    float temp = 0.0f;           // C, shown temperature; 0 without a reading
    float target = 0.0f;         // C, the drink's
    enum class Cooling : uint8_t { NotOffered, Possible, Running, TankLow } cooling = Cooling::NotOffered;
    int32_t coolingSecondsLeft = -1; // -1 unknown
    float coolingGoal = 0.0f;        // C, where the running or the last cooling ends
    enum class Result : uint8_t { None, Cooled, Stalled, TimedOut, TankLow, Stopped } result = Result::None;
};

// What to say in the status bar about the boiler, nullptr for nothing; buf holds the text when it has a time left.
inline const char *statusText(const GuardView &v, char *buf, unsigned n) {
    if (v.cooling == GuardView::Cooling::Running) {
        if (v.coolingSecondsLeft < 0)
            return "Cooling";
        std::snprintf(buf, n, "Cooling %u:%02u", static_cast<unsigned>(v.coolingSecondsLeft / 60),
                      static_cast<unsigned>(v.coolingSecondsLeft % 60));
        return buf;
    }
    return v.tooHot ? "Too hot to brew" : nullptr;
}

// What to say in the status bar while the boiler is on its way to another drink's temperature, nullptr for nothing: once
// nothing else has a word to say about the boiler or the group.
inline const char *offTargetText(const GuardView &v, char *buf, unsigned n) {
    if (v.nearTarget || !(v.temp > 0.0f) || !(v.target > 0.0f))
        return nullptr;
    std::snprintf(buf, n, "%s to %d\xC2\xB0", v.temp < v.target ? "Heating" : "Cooling", static_cast<int>(std::lround(v.target)));
    return buf;
}

// A template only so that this header needs no Controller.h: the screens' .cpp files include it.
template <class C> GuardView guardView(C *controller) {
    GuardView v;
#ifdef GM_BREW_GUARD
    const auto s = controller->getBrewGuard();
    v.tooHot = s.hold == 2; // brew_guard::Hold::TooHot
    v.limit = s.limit;
    v.secondsToLimit = s.secondsToLimit;
    v.offTarget = s.offTarget;
    v.nearTarget = !controller->isBrewOffTarget();
    v.temp = controller->getCurrentTemp();
    v.target = controller->getTargetTemp();
    v.cooling = static_cast<GuardView::Cooling>(static_cast<uint8_t>(s.cooling));
    v.coolingSecondsLeft = s.coolingSecondsLeft;
    v.coolingGoal = s.coolingGoal;
    v.result = s.coolingResult <= 5 ? static_cast<GuardView::Result>(s.coolingResult) : GuardView::Result::None;
#else
    (void)controller;
#endif
    return v;
}

} // namespace guard_view

#endif // GUARD_VIEW_H
