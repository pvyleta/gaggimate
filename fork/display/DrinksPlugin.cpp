#include "DrinksPlugin.h"

// Only builds with the drinks store have it to act on; the plugin is registered under the same flag.
#ifdef GM_DRINKS

#include <Arduino.h>
#include <DrinkStore.h>
#include <display/core/Controller.h>
#include <display/core/PluginManager.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>

namespace {
// Standby waits for the shot's summary on the wide display (10 s), so the result is seen first.
constexpr uint32_t kStandbyDelayMs = 10000;
constexpr uint32_t kTickMs = 1000;
} // namespace

DrinksPlugin &DrinksPlugin::instance() {
    static DrinksPlugin plugin;
    return plugin;
}

void DrinksPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    _controller = controller;
    DrinkStore *store = controller->getDrinkStore();
    if (store == nullptr)
        return;
    const auto list = store->list();
    if (!list.empty())
        controller->selectDrink(list.front().id);
    pluginManager->on("controller:brew:start", [this](Event const &) { onBrewStart(); });
    pluginManager->on("controller:brew:end", [this](Event const &) { onBrewEnd(); });
}

void DrinksPlugin::onBrewStart() {
    std::string profileId;
    {
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        Process *process = _controller->getProcess();
        if (process != nullptr && process->getType() == MODE_BREW)
            profileId = static_cast<BrewProcess *>(process)->profile.id.c_str();
    }
    // The shot is the selected drink's when it brews that drink's profile; a profile picked elsewhere has no drink.
    drinks::Drink drink;
    DrinkStore *store = _controller->getDrinkStore();
    const bool isDrink = store->selected(drink) && !profileId.empty() && drink.profileId == profileId;
    std::lock_guard<std::mutex> guard(_lock);
    _planner.onShotStart(isDrink ? &drink : nullptr);
    // A new brew overrides a step the last one left waiting.
    _steamPending = false;
    _standbyAtMs = 0;
}

void DrinksPlugin::onBrewEnd() {
    bool utility = true;
    uint32_t durationMs = 0;
    {
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        Process *process = _controller->getLastProcess();
        if (process != nullptr && process->getType() == MODE_BREW) {
            auto *bp = static_cast<BrewProcess *>(process);
            utility = bp->profile.utility;
            if (bp->processStarted > 0 && bp->finished >= bp->processStarted)
                durationMs = bp->finished - bp->processStarted;
        }
    }
    std::lock_guard<std::mutex> guard(_lock);
    // Carried out in loop(): this runs inside the controller's own event dispatch.
    switch (_planner.onShotEnd(utility, durationMs, millis())) {
    case after_shot::Action::Steam:
        _steamPending = true;
        break;
    case after_shot::Action::Standby:
        _standbyAtMs = millis() + kStandbyDelayMs;
        if (_standbyAtMs == 0)
            _standbyAtMs = 1;
        break;
    default:
        break;
    }
}

void DrinksPlugin::loop() {
    if (_controller == nullptr || _controller->getDrinkStore() == nullptr)
        return;
    const uint32_t now = millis();
    bool steam = false, standby = false, backToBrew = false;
    {
        std::lock_guard<std::mutex> guard(_lock);
        steam = _steamPending;
        _steamPending = false;
        if (_standbyAtMs != 0 && static_cast<int32_t>(now - _standbyAtMs) >= 0) {
            standby = true;
            _standbyAtMs = 0;
        }
        // Not in the pass that switches to steam: the tick would read the brew mode as steam left by hand.
        if (!steam && now - _lastTickMs >= kTickMs) {
            _lastTickMs = now;
            backToBrew = _planner.tick(now, _controller->getMode() == MODE_STEAM) == after_shot::Action::BackToBrew;
        }
    }
    // A new shot, or the owner choosing another mode meanwhile, overrides a step still waiting.
    if (steam && _controller->getMode() == MODE_BREW && !_controller->isActive())
        _controller->setMode(MODE_STEAM);
    if (standby && _controller->getMode() == MODE_BREW && !_controller->isActive())
        _controller->activateStandby();
    if (backToBrew) { // as the brew switch leaves steam
        _controller->deactivate();
        _controller->setMode(MODE_BREW);
    }
}

uint32_t DrinksPlugin::steamLeftMs() const {
    std::lock_guard<std::mutex> guard(_lock);
    return _planner.steamLeftMs(millis());
}

#endif // GM_DRINKS
