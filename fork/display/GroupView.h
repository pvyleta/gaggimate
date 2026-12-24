#ifndef GROUP_VIEW_H
#define GROUP_VIEW_H

#include <cstdint>

// The module's group warm-up (#380, fork/display/GroupWarmup.h), as the drinks screens need it. Without
// GM_GROUP_WARMUP nothing is held and the group's state is unknown, so nothing asks before a shot.
namespace group_view {

struct GroupView {
    bool held = false;     // shots held: the boost, or its coast back down to the target
    bool boosting = false; // the boost itself
    uint32_t boostSecondsLeft = 0;
    enum class Group : uint8_t { Unknown, Warming, Warm } group = Group::Unknown;
};

// A template only so that this header needs no Controller.h: the screens' .cpp files include it.
template <class C> GroupView groupView(C *controller) {
    GroupView v;
#ifdef GM_GROUP_WARMUP
    const auto s = controller->getGroupWarmupStatus();
    v.held = controller->isBrewHeldByGroupWarmup();
    v.boosting = s.phase == 1; // group_warmup::Phase::Boost
    v.boostSecondsLeft = v.boosting ? s.boostSecondsLeft : 0;
    v.group = s.group == 1 ? GroupView::Group::Warming : s.group == 2 ? GroupView::Group::Warm : GroupView::Group::Unknown;
#else
    (void)controller;
#endif
    return v;
}

} // namespace group_view

#endif // GROUP_VIEW_H
