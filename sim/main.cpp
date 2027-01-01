// Desktop simulator entry point. Runs the real display Controller on a single
// cooperative loop on the main thread (LVGL/SDL must stay on the main thread on
// macOS), driving the firmware's loop methods directly since the FreeRTOS tasks
// are no-ops in the simulator.
#include "ESPAsyncWebServer.h"
#include "SdlDriver.h"
#include <Arduino.h>
#include <SDL.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <display/core/Controller.h>
#include <display/plugins/ShotHistoryPlugin.h>
#include <display/ui/default/DefaultUI.h>
#include <vector>

// The generated UI event handlers reference this global (see main.h on device).
Controller controller;

// The endpoints that drive the simulator without a window, e.g. from automated tests (sim/README.md).
static void addSimRoutes() {
    gm_web_sim_route("/sim/tap", HTTP_POST, [](AsyncWebServerRequest *req) {
        if (!req->hasArg("x") || !req->hasArg("y")) {
            req->send(400, "text/plain", "POST /sim/tap?x=N&y=N[&tox=N&toy=N]\n");
            return;
        }
        const int x = req->arg("x").toInt();
        const int y = req->arg("y").toInt();
        SdlDriver::getInstance()->tap(x, y, req->hasArg("tox") ? req->arg("tox").toInt() : x,
                                      req->hasArg("toy") ? req->arg("toy").toInt() : y);
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/screenshot", HTTP_POST, [](AsyncWebServerRequest *req) {
        const std::vector<uint8_t> bmp = SdlDriver::getInstance()->screenshotBmp();
        if (bmp.empty()) {
            req->send(500, "text/plain", String("screenshot failed: ") + SDL_GetError() + "\n");
            return;
        }
        req->send(req->beginResponse(200, "image/bmp", bmp.data(), bmp.size()));
    });
    gm_web_sim_route("/sim/button", HTTP_POST, [](AsyncWebServerRequest *req) {
        const long index = req->arg("index").toInt();
        if (!req->hasArg("index") || index < 0 || index > 1 || !req->hasArg("pressed")) {
            req->send(400, "text/plain", "POST /sim/button?index=0|1&pressed=0|1\n");
            return;
        }
        controller.getClientController()->simulateButton(index, req->arg("pressed").toInt() != 0);
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/controller/restart", HTTP_POST, [](AsyncWebServerRequest *req) {
        const long down = req->hasArg("down") ? req->arg("down").toInt() : 2000;
        controller.getClientController()->simulateRestart(down > 0 ? down : 0);
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/controller/error", HTTP_POST, [](AsyncWebServerRequest *req) {
        const long code = req->arg("code").toInt();
        if (!req->hasArg("code") || code < 0) {
            req->send(400, "text/plain", "POST /sim/controller/error?code=N\n");
            return;
        }
        controller.getClientController()->simulateError(code);
        req->send(200, "text/plain", "ok\n");
    });
}

int main(int argc, char **argv) {
    // Optional: `--screenshot <path> [delayMs]` renders for a bit, saves a BMP, exits.
    const char *shotPath = nullptr;
    unsigned long shotDelayMs = 4000;
    bool apMode = false; // `--ap`: no Wi-Fi credentials, so setupWifi() falls back to the access point
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ap") == 0)
            apMode = true;
        if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            shotPath = argv[++i];
            if (i + 1 < argc)
                shotDelayMs = strtoul(argv[i + 1], nullptr, 10);
        }
    }

    controller.setup(); // builds the UI, installs the SDL driver, marks screen ready
    addSimRoutes();

    // The sim has a real network (the WebUI is reachable), so present as Wi-Fi
    // connected: seeding credentials sends setupWifi() down the STA path, and the
    // WiFi shim's begin() reports WL_CONNECTED. This makes the standby screen show
    // the clock and Wi-Fi icon (and avoids captive-portal AP mode). Seed only once.
    Settings &settings = controller.getSettings();
    if (apMode) {
        settings.setWifiSsid(""); // also drops credentials saved by an earlier run; the next normal run re-seeds
        settings.setWifiPassword("");
    } else {
        if (settings.getWifiSsid().isEmpty())
            settings.setWifiSsid("GaggiMate-Sim");
        if (settings.getWifiPassword().isEmpty())
            settings.setWifiPassword("simulator");
    }

    SdlDriver *drv = SdlDriver::getInstance();
    DefaultUI *ui = controller.getUI();
    const unsigned long start = millis();

    while (!drv->shouldQuit()) {
        controller.loop();      // connection lifecycle, comms pump, plugins
        controller.loopLogic(); // process + control logic (normally a FreeRTOS task)

        // Shot history sampling normally runs in its own FreeRTOS task (a no-op in
        // the sim), so drive record() here at its native cadence.
        {
            static unsigned long lastShotSample = 0;
            if (millis() - lastShotSample >= SHOT_LOG_SAMPLE_INTERVAL_MS) {
                lastShotSample = millis();
                ShotHistory.record();
            }
        }

        if (ui) {
            ui->loop();
            ui->loopProfiles();
        }
        gm_web_pump(); // service the embedded WebUI HTTP/WS server

        // Delete-all runs on its own task on the device (a no-op in the sim), so run it here
        if (ShotHistory.isDeleteAllInProgress()) {
            ShotHistory.runDeleteAll();
        }

        // Settings persistence normally runs in a deferred save task (a no-op in the
        // sim), so flush dirty settings to NVS periodically. save(true) is a cheap
        // no-op when nothing changed.
        {
            static unsigned long lastSave = 0;
            if (millis() - lastSave >= 2000) {
                lastSave = millis();
                controller.getSettings().save(true);
            }
        }

        // Simulated Bluetooth scale: feed the weight chosen with keys 0/3/4/5/6 into the controller like a
        // real scale would, settling over a few readings.
        {
            static unsigned long lastScale = 0;
            static float scaleWeight = 0.0f;
            if (g_simScaleTarget >= 0.0f && millis() - lastScale >= 100) {
                lastScale = millis();
                const float net = g_simScaleTarget - g_simScaleOffset; // what the scale displays after its last tare
                scaleWeight += (net - scaleWeight) * 0.35f;
                if (fabsf(net - scaleWeight) < 0.05f)
                    scaleWeight = net;
                controller.onVolumetricMeasurement(scaleWeight, VolumetricMeasurementSource::BLUETOOTH);
            }
        }

        drv->pumpAndRender();

        if (shotPath && millis() - start >= shotDelayMs) {
            if (!drv->screenshot(shotPath)) {
                fprintf(stderr, "screenshot to %s failed: %s\n", shotPath, SDL_GetError());
                return 1;
            }
            break;
        }
        delay(5);
    }
    return 0;
}
