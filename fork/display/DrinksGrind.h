#pragma once

#include <display/core/Controller.h>
#include <display/core/constants.h>

namespace drinks {

// Whether the machine can grind: a smart plug, or the alt relay switching the grinder (single boiler only: a dual
// boiler uses that relay for its steam boiler). As upstream's UI decides when to offer its grind screen.
inline bool grindAvailable(Controller *controller) {
    const Settings &settings = controller->getSettings();
    return settings.isSmartGrindActive() ||
           (!controller->getSystemInfo().capabilities.dualBoiler && settings.getAltRelayFunction() == ALT_RELAY_GRIND);
}

} // namespace drinks
