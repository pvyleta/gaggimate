#include "BoilerFillPlugin.h"
#include <WiFi.h>
#include <display/core/Controller.h>
#include <display/core/Event.h>
#include <display/core/process/PumpProcess.h>
#ifdef GM_DRINKS
#include <DrinksPlugin.h>
#endif

void BoilerFillPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    this->controller = controller;
    pluginManager->on("controller:ready", [this](Event const &) {
        this->controller->startProcess(new PumpProcess(this->controller->getSettings().getStartupFillTime()));
    });
    pluginManager->on("controller:mode:change", [this](Event const &event) {
        int newMode = event.getInt("value");
#ifdef GM_DRINKS
        if (DrinksPlugin::instance().leavingSteamQuietly())
            return; // the drink's steam timeout: the drinks plugin runs the fill when the machine is used again
#endif
        if (newMode != MODE_STEAM && newMode != MODE_STANDBY && this->controller->getMode() == MODE_STEAM) {
            this->controller->startProcess(new PumpProcess(this->controller->getSettings().getSteamFillTime()));
        }
    });
}
