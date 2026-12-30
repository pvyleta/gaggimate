#ifndef MODULE_ROLLBACK_H
#define MODULE_ROLLBACK_H

// A display plugin (Controller::setup() registers it): the module keeps a new image of its own only once it runs healthy,
// and otherwise goes back to the image it ran before. Built with -DGM_MODULE_ROLLBACK (env:display-headless-n16r8).
//
// The image an update wrote boots on trial: the bootloader marks it pending verify, and Arduino would mark it valid at
// once, but this plugin's verifyRollbackLater() stops that. A task of its own then runs the check of ModuleTrial.h about
// once a second: it marks the image valid once healthy, or rolls it back if it is not healthy in time. A restart before
// either (a crash, a watchdog, a power cut) makes the bootloader roll it back by itself. The task is separate from the
// Arduino loop so that a stalled loop cannot hold the rollback off; the loop only says that it runs.
//
// What happened is logged with ESP_LOG and into the controller log served over Wi-Fi (ControllerLog). The last trial's
// outcome is kept in the preferences, so that the image that runs after a rollback can say why the other one went back.
#ifdef GM_MODULE_ROLLBACK

#include <Preferences.h>
#include <atomic>
#include <cstdint>
#include <display/core/Plugin.h>

#include "ModuleTrial.h"

class ModuleRollback : public Plugin {
  public:
    static ModuleRollback &instance();
    // Reads the running image's state, reports a rolled-back image in the other slot, and starts the check if this image
    // runs on trial.
    void setup(Controller *controller, PluginManager *pluginManager) override;
    // Marks the Arduino loop as running.
    void loop() override;

  private:
    ModuleRollback() = default;

    static constexpr uint32_t PERIOD_MS = 1000;
    static constexpr size_t LINE = 200;

    std::atomic<uint32_t> _loopMs{0};
    std::atomic<bool> _webServer{false};
    std::atomic<bool> _updating{false};
    bool _homeWifiSet = false;
    Preferences _record; // the last trial: setup() and then the task
    bool _recordOpen = false;
    char _startLine[LINE] = {}; // logged into the controller log once it is attached
    char _otherLine[LINE] = {};
    char _slot[17] = {}; // the other slot's partition label

    static void taskFn(void *arg);
    void run();
    gm::trial::Health sample() const;
    void reportOtherSlot();
    bool keep(); // marks the running image valid and records it; false if that failed
    void saveOutcome(gm::trial::Outcome outcome, gm::trial::Fault fault);
    void note(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};

#endif // GM_MODULE_ROLLBACK
#endif // MODULE_ROLLBACK_H
