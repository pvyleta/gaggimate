#include "DrinksPlugin.h"

// Only builds with the drinks store have it to act on; the plugin is registered under the same flag.
#ifdef GM_DRINKS

#include <Arduino.h>
#include <DrinkStore.h>
#include <GroupView.h>
#include <GuardView.h>
#include <display/core/Controller.h>
#include <display/core/PluginManager.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/core/process/PumpProcess.h>
#include <lvgl.h>

namespace {
// Standby waits for the shot's summary on the wide display (30 s), so the result is seen first.
constexpr uint32_t kStandbyDelayMs = 30000;
constexpr uint32_t kTickMs = 1000;
// An unanswered question about the group goes away: a later press asks afresh.
constexpr uint32_t kAskShownMs = 60000;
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
    _switchAnswered = false; // the answer went to this shot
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
    bool finished = false;
    uint32_t durationMs = 0;
    {
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        Process *process = _controller->getLastProcess();
        if (process != nullptr && process->getType() == MODE_BREW) {
            auto *bp = static_cast<BrewProcess *>(process);
            utility = bp->profile.utility;
            finished = bp->processPhase == ProcessPhase::FINISHED; // a stop by hand leaves it running
            if (bp->processStarted > 0 && bp->finished >= bp->processStarted)
                durationMs = bp->finished - bp->processStarted;
        }
    }
    std::lock_guard<std::mutex> guard(_lock);
    // Carried out in loop(): this runs inside the controller's own event dispatch.
    switch (_planner.onShotEnd(utility, durationMs, millis(), finished)) {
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
    if (_askingAboutGroup && (now - _askedAtMs >= kAskShownMs || _controller->getMode() != MODE_BREW || _controller->isActive() ||
                              group_view::groupView(_controller).group != group_view::GroupView::Group::Warming))
        _askingAboutGroup = false;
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
    if (backToBrew) {
        // As the brew switch leaves steam, but quietly: nobody may be there, so Boiler Fill's pump run waits until the
        // screen is touched or a brew starts.
        _controller->deactivate();
        _leavingQuietly = true;
        _controller->setMode(MODE_BREW);
        _leavingQuietly = false;
        if (_controller->getSettings().isBoilerFillActive()) {
            std::lock_guard<std::mutex> guard(_lock);
            _fillHeld = true;
            _fillHeldAtMs = millis();
        }
    }
    bool fillNow = false, brewNow = false, fillRanItsTime = false, noProcess = false;
    {
        // A fill that has run its time stays the current process until the controller's loop moves it to the last one;
        // only then do both reads below describe the same fill.
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        noProcess = _controller->getProcess() == nullptr;
        Process *last = _controller->getLastProcess();
        fillRanItsTime = last != nullptr && last->getType() == MODE_WATER && last->isComplete();
    }
    {
        std::lock_guard<std::mutex> guard(_lock);
        const int mode = _controller->getMode();
        if (_fillHeld && (mode == MODE_STEAM || mode == MODE_STANDBY))
            _fillHeld = false; // the next way out of steam fills as usual
        // A touch since the fill was held; LVGL counts the time since the last one. millis() is read here, after the
        // hold was stamped, so the difference cannot wrap.
        if (_fillHeld && mode == MODE_BREW && !_controller->isActive() &&
            lv_disp_get_inactive_time(nullptr) < millis() - _fillHeldAtMs) {
            _fillHeld = false;
            _fillRunning = true;
            fillNow = true;
        }
        if (_fillRunning && !fillNow && noProcess) {
            _fillRunning = false;
            // Only after a full run: a fill stopped by hand (the brew switch off) brews nothing.
            brewNow = _brewAfterFill && fillRanItsTime;
            _brewAfterFill = false;
        }
    }
    if (fillNow)
        startHeldFill();
    if (brewNow && _controller->getMode() == MODE_BREW)
        _controller->activate();
}

void DrinksPlugin::startHeldFill() { _controller->startProcess(new PumpProcess(_controller->getSettings().getSteamFillTime())); }

bool DrinksPlugin::fillBeforeBrew(bool active) {
    bool start = false;
    {
        std::lock_guard<std::mutex> guard(_lock);
        if (_fillRunning && active) {
            _brewAfterFill = true;
            return true;
        }
        if (active || !_fillHeld)
            return false;
        _fillHeld = false;
        _fillRunning = true;
        _brewAfterFill = true;
        start = true;
    }
    if (start)
        startHeldFill();
    return true;
}

bool DrinksPlugin::askBeforeBrew() {
    if (_groupAnswered.exchange(false))
        return false;
    if (_askingAboutGroup.exchange(false)) {
        // Asked already: the second press is the answer. It stands a minute, so that a question activate() asks next
        // (a warning set to Error, the boiler off its target) gets its own answer from the press after.
        _switchAnsweredAtMs = millis();
        _switchAnswered = true;
        return false;
    }
    if (_switchAnswered && millis() - _switchAnsweredAtMs < kAnswerStandsMs)
        return false;
    _switchAnswered = false;
    const bool grinds = _controller->drinkGrindsNow();
    // Brew now came before the drink's grind: the brew of that coffee does not ask again. Once the coffee is gone
    // (another drink, steam, standby), the answer goes with it.
    if (_answeredBeforeGrind.exchange(false) && !grinds && _controller->drinkIsGround())
        return false;
    // A boiler too hot holds the shot, and one off its target asks the controller's question, which covers the group's.
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    if (boiler.tooHot || boiler.offTarget)
        return false;
    const group_view::GroupView group = group_view::groupView(_controller);
    // A drink that grinds first asks before the grind, so that no coffee is ground for a shot that waits. During the
    // boost and its coast the warm-up holds shots itself.
    if (_controller->getMode() != MODE_BREW || _controller->isActive() || group.held ||
        group.group != group_view::GroupView::Group::Warming)
        return false;
    _askedAtMs = millis();
    _askingAboutGroup = true;
    return true;
}

void DrinksPlugin::coolNow() {
    _askingAboutCooling = false;
#ifdef GM_BREW_GUARD
    _controller->startCooling();
#endif
}

void DrinksPlugin::brewNow() {
    _askingAboutGroup = false;
    _answeredBeforeGrind = _controller->drinkGrindsNow();
    _groupAnswered = true;
    _controller->activate();
    _groupAnswered = false; // activate() may not have reached the ask (a fill first, say): it does not carry over
}

bool DrinksPlugin::steamOffered() const {
    std::lock_guard<std::mutex> guard(_lock);
    return _planner.steamOffered();
}

void DrinksPlugin::steamNow() {
    std::lock_guard<std::mutex> guard(_lock);
    if (_planner.takeOfferedSteam(millis()))
        _steamPending = true; // loop() switches, as after a finished shot
}

uint32_t DrinksPlugin::steamLeftMs() const {
    std::lock_guard<std::mutex> guard(_lock);
    return _planner.steamLeftMs(millis());
}

#endif // GM_DRINKS
