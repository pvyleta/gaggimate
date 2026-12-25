#pragma once
#ifndef STATIC_PROFILES_H
#define STATIC_PROFILES_H
#include <display/core/constants.h>
#include <display/models/profile.h>

// Phase 0 duration is a placeholder: Controller::onFlush() sets it from the flush duration setting (GM-201).
const Profile FLUSH_PROFILE{.label = "Flush",
                            .type = "standard",
                            .utility = true,
                            .temperature = 93,
                            .phases = {Phase{.name = "Flush",
                                             .phase = PhaseType::PHASE_TYPE_BREW,
                                             .valve = 1,
                                             .duration = DEFAULT_FLUSH_DURATION_S,
                                             .pumpIsSimple = true,
                                             .pumpSimple = 100},
                                       Phase{.name = "Drain",
                                             .phase = PhaseType::PHASE_TYPE_BREW,
                                             .valve = 1,
                                             .duration = FLUSH_DRAIN_DURATION_S,
                                             .pumpIsSimple = true,
                                             .pumpSimple = 0}}};

#ifdef GM_BREW_GUARD
// Cools the boiler (fork/display/BrewGuard.h): cold water out of the steam wand, the brew valve shut, at the pressure of
// the web UI's cooling tool. The temperature is far below any boiler that needs cooling, so the heater stays off.
// Controller::updateCoolingLocked() ends it; the duration only backs that up.
const Profile COOLING_PROFILE{
    .label = "Cool the boiler",
    .type = "pro",
    .utility = true,
    .temperature = 20,
    .phases = {Phase{.name = "Cool",
                     .phase = PhaseType::PHASE_TYPE_BREW,
                     .valve = 0,
                     .duration = 62,
                     .pumpIsSimple = false,
                     .pumpAdvanced = PumpAdvanced{.target = PumpTarget::PUMP_TARGET_PRESSURE, .pressure = 2.0f, .flow = 0.0f}}}};
#endif

#endif // STATIC_PROFILES_H
