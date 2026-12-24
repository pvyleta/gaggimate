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
};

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

// What to say in the status bar about the group, nullptr for nothing; buf holds the text when it has a time left.
inline const char *statusText(const GroupView &v, char *buf, unsigned n) {
    if (v.boosting) {
        if (v.boostSecondsLeft == 0)
            return "Boost";
        std::snprintf(buf, n, "Boost %u:%02u", static_cast<unsigned>(v.boostSecondsLeft / 60),
                      static_cast<unsigned>(v.boostSecondsLeft % 60));
        return buf;
    }
    if (v.held)
        return "Cooling";
    if (v.group != GroupView::Group::Warming)
        return nullptr;
    if (v.warmSecondsLeft == 0)
        return "Group warming";
    std::snprintf(buf, n, "Group warming %u:%02u", static_cast<unsigned>(v.warmSecondsLeft / 60),
                  static_cast<unsigned>(v.warmSecondsLeft % 60));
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
#else
    (void)controller;
#endif
    return v;
}

} // namespace group_view

#endif // GROUP_VIEW_H
