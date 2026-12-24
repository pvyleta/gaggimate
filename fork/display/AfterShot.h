#ifndef AFTER_SHOT_H
#define AFTER_SHOT_H

#include <cstdint>

#include <Drinks.h>

// What a drink does once its shot ends (#386): nothing, steam (and back to brew after the drink's timeout), or
// standby. Pure: the drinks plugin feeds it the shot's start and end and the time, and carries out what it returns.
namespace after_shot {

// Shots up to this long were stopped by mistake or failed; the shot history drops them too, so they start nothing.
constexpr uint32_t kMinShotMs = 7500;

enum class Action : uint8_t { None, Steam, OfferSteam, Standby, BackToBrew };

class Planner {
  public:
    // A brew started. drink is the drink it brews, or null when it brews a profile no drink was picked for.
    void onShotStart(const drinks::Drink *drink) {
        _after = drink != nullptr ? drink->after : drinks::AfterShot::None;
        _steamTimeoutMs = drink != nullptr ? drink->steamTimeoutMin * 60000u : 0;
        _steamSince = 0;
        _steaming = false;
        _offerTimeoutMs = 0;
    }

    // The brew ended; finished: it reached its end by itself, not stopped by hand. What to do now. A steam drink's shot
    // stopped by hand only offers steam: a stop often means the shot went wrong, and steam would heat for nothing.
    Action onShotEnd(bool utility, uint32_t durationMs, uint32_t now, bool finished) {
        const drinks::AfterShot after = _after;
        _after = drinks::AfterShot::None;
        if (utility || durationMs <= kMinShotMs)
            return Action::None;
        switch (after) {
        case drinks::AfterShot::Steam:
            if (!finished) {
                _offerTimeoutMs = _steamTimeoutMs;
                return Action::OfferSteam;
            }
            _steaming = true;
            _steamSince = now;
            return Action::Steam;
        case drinks::AfterShot::Standby:
            return Action::Standby;
        default:
            return Action::None;
        }
    }

    // The offered steam taken: it runs as if the shot had finished, timeout included. False when none was offered.
    bool takeOfferedSteam(uint32_t now) {
        if (_offerTimeoutMs == 0)
            return false;
        _steamTimeoutMs = _offerTimeoutMs;
        _offerTimeoutMs = 0;
        _steaming = true;
        _steamSince = now;
        return true;
    }
    bool steamOffered() const { return _offerTimeoutMs != 0; }

    // Now and then. Back to brew once the steam has had its time; a hand that leaves steam mode first cancels it.
    // Steam mode runs its own process all along, so that one does not hold the return back.
    Action tick(uint32_t now, bool inSteamMode) {
        if (!_steaming)
            return Action::None;
        if (!inSteamMode) {
            _steaming = false;
            return Action::None;
        }
        if (now - _steamSince < _steamTimeoutMs)
            return Action::None;
        _steaming = false;
        return Action::BackToBrew;
    }

    // While steaming for a drink: the time left before brew, for a screen to show.
    bool steaming() const { return _steaming; }
    uint32_t steamLeftMs(uint32_t now) const {
        if (!_steaming || now - _steamSince >= _steamTimeoutMs)
            return 0;
        return _steamTimeoutMs - (now - _steamSince);
    }

  private:
    drinks::AfterShot _after = drinks::AfterShot::None;
    uint32_t _steamTimeoutMs = 0;
    uint32_t _offerTimeoutMs = 0; // the offered steam's timeout; 0: none offered
    uint32_t _steamSince = 0;
    bool _steaming = false;
};

} // namespace after_shot

#endif // AFTER_SHOT_H
