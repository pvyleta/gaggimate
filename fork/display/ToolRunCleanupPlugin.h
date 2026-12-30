#ifndef TOOL_RUN_CLEANUP_PLUGIN_H
#define TOOL_RUN_CLEANUP_PLUGIN_H

#include <Arduino.h>
#include <ToolRunCleanup.h>
#include <display/core/Plugin.h>
#include <mutex>

class ProfileManager;

// Puts the machine back after a pump tool of the web UI whose page is gone: Standby, the previous profile, and the tool's
// profile deleted (#513, ToolRunCleanup.h says when). Built with -DGM_TOOL_RUN_CLEANUP.
class ToolRunCleanupPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    // The profile to select in place of a tool's, as profileToPutBack() in web/src/utils/toolProfile.js picks it. Empty: none.
    String profileToPutBack(const String &previous) const;

    Controller *_controller = nullptr;
    ProfileManager *_profiles = nullptr;
    std::mutex _lock; // a profile is selected on the web server's task too, loop() is the main one
    tool_run::Cleanup _cleanup;
};

#endif // TOOL_RUN_CLEANUP_PLUGIN_H
