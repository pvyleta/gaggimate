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
 * cannot hold the rollback off. Any restart before the image is marked valid makes the bootloader go back to the
 * previous image: a crash or watchdog reset, but also a power cycle or a restart asked for in the web UI.
 */
class OtaRollbackPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    static void checkTask(void *arg);
    void runCheck();
    ota_health::Health sample() const;
    bool markValid();

    bool homeWifiConfigured = false;
    std::atomic<uint32_t> lastLoop{0};
    std::atomic<bool> webServerStarted{false};
    std::atomic<bool> updateRunning{false};
    std::atomic<bool> decided{false}; // kept or rolled back, by the check task or an update start
};

#endif // OTAROLLBACKPLUGIN_H
