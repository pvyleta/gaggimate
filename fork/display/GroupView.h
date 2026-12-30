#ifndef GROUP_VIEW_H
#define GROUP_VIEW_H

#include <cstdint>
#include <cstdio>

// The module's group warm-up (#380, fork/display/GroupWarmup.h), as the drinks screens need it. Without
// GM_GROUP_WARMUP nothing is held and the group's state is unknown, so nothing asks before a shot.
namespace group_view {

struct GroupView {
    bool held = false;     // shots held: the boost, or its coast back down to the target
    bool boosting = false; // the boost itself
    uint32_t boostSecondsLeft = 0;
    uint32_t warmSecondsLeft = 0; // the warm-up's estimate of the group's time to warm, 0 when it has none
    enum class Group : uint8_t { Unknown, Warming, Warm } group = Group::Unknown;
    float groupTempC = -1.0f; // the warm-up's estimate of the group, shown C; below 0 when it has none
};

// The estimate came after the rest of the warm-up's status (PR 475): read it where the status has it.
template <class S> auto groupTempOf(const S &s, int) -> decltype(static_cast<float>(s.groupTempC)) { return s.groupTempC; }
template <class S> float groupTempOf(const S &, long) { return -1.0f; }

#ifdef GAGGIMATE_SIM
// The simulator's tests set the group's state through /sim/group: its mock controller reports no heater duty, so the
// warm-up does not reach every state by itself, and without GM_GROUP_WARMUP it has none.
struct SimOverride {
    bool set = false;
    GroupView view;
};
inline SimOverride &simOverride() {
    static SimOverride o;
    return o;
}
#endif

// One countdown to a warm group (Petr, 2026-12-24), in whole minutes rounded up, 0 while unknown: the warm-up's estimate of
// the group, which it gives once the boost has ended and which only counts down. The boost alone has no total yet.
inline uint32_t readyMinutes(const GroupView &v) {
    if (v.boosting || (!v.held && v.group != GroupView::Group::Warming))
        return 0;
    return (v.warmSecondsLeft + 59) / 60;
}

// What to say in the status bar about the group, nullptr for nothing; buf holds the text when it has a time left. The
// countdown names the group: a shot is possible long before it ends (Petr, 2026-12-28).
inline const char *statusText(const GroupView &v, bool canBrew, char *buf, unsigned n) {
    if (!v.boosting && !v.held && v.group != GroupView::Group::Warming)
        return nullptr;
    const uint32_t minutes = readyMinutes(v);
    if (minutes == 0)
        return canBrew ? "Group warming" : "Warming up";
    std::snprintf(buf, n, "Group warm in %u min", static_cast<unsigned>(minutes));
    return buf;
}

// A template only so that this header needs no Controller.h: the screens' .cpp files include it.
template <class C> GroupView groupView(C *controller) {
    GroupView v;
#ifdef GAGGIMATE_SIM
    if (simOverride().set)
        return simOverride().view;
#endif
#ifdef GM_GROUP_WARMUP
    const auto s = controller->getGroupWarmupStatus();
    v.held = controller->isBrewHeldByGroupWarmup();
    v.boosting = s.phase == 1; // group_warmup::Phase::Boost
    v.boostSecondsLeft = v.boosting ? s.boostSecondsLeft : 0;
    v.warmSecondsLeft = s.groupSecondsLeft > 0 ? static_cast<uint32_t>(s.groupSecondsLeft) : 0; // -1: no estimate
    v.group = s.group == 1 ? GroupView::Group::Warming : s.group == 2 ? GroupView::Group::Warm : GroupView::Group::Unknown;
    v.groupTempC = groupTempOf(s, 0);
#else
    (void)controller;
#endif
    return v;
}

} // namespace group_view

#endif // GROUP_VIEW_H
