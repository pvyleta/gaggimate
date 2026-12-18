#ifndef OTAROLLBACKPLUGIN_H
#define OTAROLLBACKPLUGIN_H

#include "../core/Plugin.h"
#include "OtaHealthCheck.h"
#include <atomic>

/**
 * Keeps a freshly installed display image only once it runs healthy (OtaHealthCheck.h); otherwise the bootloader
 * boots the previous one again.
 *
 * The bootloader starts an image written by an OTA as "pending verify". Arduino would mark it valid before setup();
 * this plugin defers that (verifyRollbackLater()) and runs the check in a task of its own, so that a stalled main loop
 * cannot hold the rollback off. A crash, a watchdog reset or a power cycle before the image is marked valid makes the
 * bootloader go back to the previous image; a deliberate restart of a healthy image keeps it.
 */
class OtaRollbackPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    static void onRestart();
    static void checkTask(void *arg);
    void runCheck();
    ota_health::Health sample() const;
    void keep(const char *why);
    bool markValid();

    static OtaRollbackPlugin *instance;
    std::atomic<uint32_t> lastLoop{0};
    std::atomic<bool> webServerStarted{false};
    std::atomic<bool> decided{false}; // kept or rolled back
};

#endif // OTAROLLBACKPLUGIN_H
