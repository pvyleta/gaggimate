#ifndef PROFILE_PLAN_H
#define PROFILE_PLAN_H

#include <ShotTrace.h>
#include <display/models/profile.h>

// What a profile will do, as a trace the shot graph can draw (#417): the pump's pressure and flow over the shot, the
// same simulation as the profile picker's card and the web UI's chart (the pump target ramps over each phase's
// transition, the other value is its limit). A phase that runs the pump at a fixed power has neither: its power, in
// percent, takes the weight's place; a value that does not apply is -1 (not drawn).
namespace profile_plan {

inline float ease(float t, TransitionType type) {
    if (t <= 0.0f)
        return 0.0f;
    if (t >= 1.0f)
        return 1.0f;
    switch (type) {
    case TransitionType::LINEAR:
        return t;
    case TransitionType::EASE_IN:
        return t * t;
    case TransitionType::EASE_OUT:
        return 1.0f - (1.0f - t) * (1.0f - t);
    case TransitionType::EASE_IN_OUT:
        return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
    case TransitionType::INSTANT:
    default:
        return 1.0f;
    }
}

constexpr uint32_t kStepMs = 100;

inline void plan(const Profile &profile, shot_trace::Trace &out) {
    out.start();
    if (profile.phases.empty())
        return;
    float startPressure = 0.0f, startFlow = 0.0f, pressure = 0.0f, flow = 0.0f;
    float targetPressure = profile.phases[0].pumpAdvanced.pressure;
    float targetFlow = profile.phases[0].pumpAdvanced.flow;
    uint32_t t = 0;
    for (size_t i = 0; i < profile.phases.size(); i++) {
        const Phase &phase = profile.phases[i];
        if (i > 0) {
            startPressure = pressure;
            startFlow = flow;
            targetFlow = phase.pumpAdvanced.flow == -1 ? flow : phase.pumpAdvanced.flow;
            targetPressure = phase.pumpAdvanced.pressure == -1 ? pressure : phase.pumpAdvanced.pressure;
        }
        const bool simple = phase.pumpIsSimple;
        const bool byPressure = !simple && phase.pumpAdvanced.target == PumpTarget::PUMP_TARGET_PRESSURE;
        const float transition = phase.transition.duration > 0.0f ? phase.transition.duration : phase.duration;
        const uint32_t lengthMs = static_cast<uint32_t>(phase.duration * 1000.0f);
        for (uint32_t p = 0; p <= lengthMs; p += kStepMs) {
            const float a = transition > 0.0f ? ease(p / 1000.0f / transition, phase.transition.type) : 1.0f;
            flow = !simple && !byPressure ? startFlow + (targetFlow - startFlow) * a : (simple ? 0.0f : phase.pumpAdvanced.flow);
            pressure =
                byPressure ? startPressure + (targetPressure - startPressure) * a : (simple ? 0.0f : phase.pumpAdvanced.pressure);
            const float power = simple ? static_cast<float>(phase.pumpSimple) : -1.0f;
            out.add({t + p, simple ? -1.0f : std::max(pressure, 0.0f), simple ? -1.0f : std::max(flow, 0.0f), power,
                     phase.temperature});
        }
        t += lengthMs;
    }
}

} // namespace profile_plan

#endif // PROFILE_PLAN_H
