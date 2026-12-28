// The plugin is registered under the same flag.
#ifdef GM_TOOL_RUN_CLEANUP

#include "ToolRunCleanupPlugin.h"

#include <display/core/Controller.h>
#include <display/core/PluginManager.h>
#include <display/core/ProfileManager.h>
#include <display/core/constants.h>

static constexpr const char *LOG_TAG = "ToolRunCleanup";

void ToolRunCleanupPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    _controller = controller;
    _profiles = controller->getProfileManager();
    // The profile of the start is selected already.
    _cleanup.selected(controller->getSettings().getSelectedProfile().c_str(), millis());
    pluginManager->on("profiles:profile:select", [this](Event const &event) {
        std::lock_guard<std::mutex> guard(_lock);
        _cleanup.selected(event.getString("id").c_str(), millis());
    });
}

void ToolRunCleanupPlugin::loop() {
    const int mode = _controller->getMode();
    // In steam and water mode somebody uses the machine; it is put back once they leave them.
    const bool idle =
        (mode == MODE_BREW || mode == MODE_STANDBY) && !_controller->isActive() && _controller->getSystemState() == SYSTEM_READY;
    String tool;
    String previous;
    {
        std::lock_guard<std::mutex> guard(_lock);
        if (!_cleanup.due(idle, millis()))
            return;
        tool = _cleanup.toolProfile().c_str();
        previous = _cleanup.previous().c_str();
    }
    const String target = profileToPutBack(previous);
    if (target.isEmpty()) {
        ESP_LOGW(LOG_TAG, "No profile to select in place of %s", tool.c_str());
        return;
    }
    ESP_LOGI(LOG_TAG, "Nobody put %s back: Standby and profile %s", tool.c_str(), target.c_str());
    // Standby first: in Brew the previous profile would heat the boiler.
    if (mode != MODE_STANDBY)
        _controller->activateStandby();
    if (_profiles->selectProfile(target) && _profiles->profileExists(tool) && !_profiles->deleteProfile(tool))
        ESP_LOGW(LOG_TAG, "Could not delete %s", tool.c_str());
}

String ToolRunCleanupPlugin::profileToPutBack(const String &previous) const {
    if (!previous.isEmpty() && _profiles->profileExists(previous))
        return previous;
    const auto brews = [this](const String &id) {
        Profile profile{};
        return !tool_run::isToolProfile(id.c_str()) && _profiles->loadProfile(id, profile) && !profile.utility;
    };
    for (const String &id : _profiles->getFavoritedProfiles(true))
        if (brews(id))
            return id;
    for (const String &id : _profiles->listProfiles())
        if (brews(id))
            return id;
    return "";
}

#endif // GM_TOOL_RUN_CLEANUP
