#include "ImprovPlugin.h"

#ifdef GM_DISPLAY_LOG
#include <DisplayLog.h> // fork/display
#endif
#include <ImprovWiFiLibrary.h>
#include <display/core/Controller.h>
#include <version.h>

static ImprovPlugin *instance = nullptr;

#ifdef GM_IMPROV_UART0 // the fork's: a board whose USB port is a USB-serial chip on UART0, not the ESP32's own USB
static HardwareSerial &port = Serial0;
#else
static auto &port = Serial;
#endif

static ImprovTypes::ChipFamily currentChipFamily() { return ImprovTypes::CF_ESP32_S3; }

void ImprovPlugin::setup(Controller *_controller, PluginManager *pluginManager) {
    controller = _controller;
    instance = this;

    Settings &settings = controller->getSettings();
    firmwareVersion = BUILD_GIT_VERSION;
    deviceName = settings.getMdnsName();
    deviceUrl = "http://" + settings.getMdnsName() + ".local/";

#ifdef GM_IMPROV_UART0
    port.begin(115200); // the log's speed: it goes on writing to the same port
#endif
    improv = new ImprovWiFi(&port);
    improv->setDeviceInfo(currentChipFamily(), "GaggiMate", firmwareVersion.c_str(), deviceName.c_str(), deviceUrl.c_str());
    improv->setCustomConnectWiFi(onConnectWifi);
    improv->onImprovConnected(onConnected);
}

void ImprovPlugin::loop() {
    if (improv == nullptr) {
        return;
    }
    // The library reads one byte per handleSerial() call; drain the RX buffer
    // each pass so a multi-byte command isn't dribbled out over many 50ms loops.
    while (!rebootPending && port.available() > 0) {
#ifdef GM_DISPLAY_LOG // the fork's: the command that sends the display's own log over USB (#615)
        DisplayLog::instance().onSerial(static_cast<char>(port.peek()), port);
#endif
        improv->handleSerial();
    }
    if (rebootPending) {
        port.flush(); // let the Improv success/device-URL response drain first
        delay(200);
        ESP.restart();
    }
}

bool ImprovPlugin::onConnectWifi(const char *ssid, const char *password) {
    if (instance == nullptr || instance->controller == nullptr) {
        return false;
    }
    // Save and report success without connecting; setupWifi() connects on reboot.
    Settings &settings = instance->controller->getSettings();
    settings.setWifiSsid(String(ssid));
    settings.setWifiPassword(String(password));
    settings.save(true); // synchronous persist before the reboot
    ESP_LOGI("ImprovPlugin", "Stored Wi-Fi credentials for '%s' via Improv, rebooting", ssid);
    return true;
}

void ImprovPlugin::onConnected(const char *ssid, const char *password) {
    if (instance != nullptr) {
        instance->rebootPending = true;
    }
}
