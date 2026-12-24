#ifndef DRINKS_PLUGIN_H
#define DRINKS_PLUGIN_H

#include <atomic>
#include <cstdint>
#include <mutex>

#include <AfterShot.h>
#include <display/core/Plugin.h>

// What the drinks do around a shot (#386). At start the default (first) drink is selected, so the machine heats for
// it and the brew switch, which brews the selected profile, starts it. When a drink's shot ends, its after-shot step
// runs: steam, then back to brew after the drink's timeout; or standby once the shot's summary has been shown.
class DrinksPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

    // The time left before steam goes back to brew, 0 when no drink is steaming; for the screens.
    uint32_t steamLeftMs() const;

    // A steam drink's shot stopped by hand offers steam instead of switching to it; steamNow() takes the offer.
    bool steamOffered() const;
    void steamNow();

    // While the drink's steam timeout leaves steam: Boiler Fill holds its pump run until the machine is used again.
    bool leavingSteamQuietly() const { return _leavingQuietly; }

    // Controller::activate() asks before a brew: true when the held boiler fill runs first (or runs now), and the brew
    // follows once it has run its time.
    bool fillBeforeBrew(bool active);

    // While the group head still warms (#380), a brew from the drinks screen or the brew switch asks first. True: the
    // brew waits for the answer; a second press of the brew switch, or Brew now, brews. Unknown never asks.
    bool askBeforeBrew();
    bool askingAboutGroup() const { return _askingAboutGroup; }
    void brewNow();
    void dontBrew() { _askingAboutGroup = false; }

    // Cooling the boiler through the steam wand (#470) asks first, for a jug under the wand and its valve open.
    void askCooling() { _askingAboutCooling = true; }
    bool askingAboutCooling() const { return _askingAboutCooling; }
    void coolNow();
    void dontCool() { _askingAboutCooling = false; }

    static DrinksPlugin &instance();

  private:
    Controller *_controller = nullptr;
    // Events come from the logic task, loop() from the main one.
    mutable std::mutex _lock;
    after_shot::Planner _planner;
    bool _steamPending = false;
    uint32_t _standbyAtMs = 0; // 0: none pending
    uint32_t _lastTickMs = 0;
    bool _leavingQuietly = false; // only the loop task sets it, around its own setMode()
    bool _fillHeld = false;       // Boiler Fill's run after steam waits for the next touch or brew
    uint32_t _fillHeldAtMs = 0;
    bool _fillRunning = false;   // that run is going
    bool _brewAfterFill = false; // a brew asked for during it starts when it has run its time

    std::atomic<bool> _askingAboutGroup{false};
    std::atomic<bool> _groupAnswered{false};       // Brew now: the next ask lets the brew through
    std::atomic<bool> _answeredBeforeGrind{false}; // and the brew after the drink's grind
    uint32_t _askedAtMs = 0;
    static constexpr uint32_t kAnswerStandsMs = 60000;
    std::atomic<bool> _switchAnswered{false}; // the brew switch answered the group's question
    uint32_t _switchAnsweredAtMs = 0;
    std::atomic<bool> _askingAboutCooling{false};

    void startHeldFill();

    void onBrewStart();
    void onBrewEnd();
};

#endif // DRINKS_PLUGIN_H
