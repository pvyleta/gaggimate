#ifndef DRINKS_PLUGIN_H
#define DRINKS_PLUGIN_H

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

    static DrinksPlugin &instance();

  private:
    Controller *_controller = nullptr;
    // Events come from the logic task, loop() from the main one.
    mutable std::mutex _lock;
    after_shot::Planner _planner;
    bool _steamPending = false;
    uint32_t _standbyAtMs = 0; // 0: none pending
    uint32_t _lastTickMs = 0;

    void onBrewStart();
    void onBrewEnd();
};

#endif // DRINKS_PLUGIN_H
