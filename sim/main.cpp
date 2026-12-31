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
#if defined(GM_WIDE_UI) && defined(GM_DRINKS)
#include <DescalePlan.h>
#include <GroupView.h>
#include <IdleClock.h>
#endif
#include <fstream>
#include <iterator>
#include <sim_clock.h>
#include <sim_tasks.h>
#include <vector>

// The generated UI event handlers reference this global (see main.h on device).
Controller controller;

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

    gm_sim_run_task("StorageFigures"); // WebUIPlugin's read of how full the storage is
    gm_sim_run_task("UpdateCheck");    // WebUIPlugin's search for the latest release
    gm_sim_run_task("SaveLog");        // the fork's display log goes to its file
    gm_sim_run_task("CtrlSlots");      // the fork's controller update at start runs against SimJ1's controller
    controller.setup(); // builds the UI, installs the SDL driver, marks screen ready

    // Test hooks for runs without a window (T-69): set a rocker, or restart the mock controller.
    //   POST /sim/switch?index=0&on=1          brew (0) or steam (1) rocker on (1) or off (0)
    //   POST /sim/controller/restart?down=2000 the link drops and comes back after `down` ms (default 2000)
    //   ...&settle=1300                        its first read has every rocker off, and the ones that are on read on 1.3 s later
    //   POST /sim/controller/error?code=64     the controller reports error 64; code=0 is its report that clears it
    //   POST /sim/controller/autotune?step=1   the controller reports an autotune result, with (1) or without (0) its step
    //                                          response
    //   GET  /sim/controller/heater            the boiler step response the module last sent with the heater settings
    gm_web_sim_route("/sim/switch", [](AsyncWebServerRequest *req) {
        const int index = req->arg("index").toInt();
        if (req->method() != HTTP_POST || (index != 0 && index != 1) || !req->hasArg("on")) {
            req->send(400, "text/plain", "POST /sim/switch?index=0|1&on=0|1\n");
            return;
        }
        if (!controller.getClientController()->setSwitch(static_cast<uint8_t>(index), req->arg("on").toInt() != 0)) {
            req->send(500, "text/plain", "set, but sim_data/switches could not be written\n");
            return;
        }
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/controller/restart", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST) {
            req->send(400, "text/plain", "POST /sim/controller/restart[?down=ms][&settle=ms]\n");
            return;
        }
        const long down = req->hasArg("down") ? req->arg("down").toInt() : 2000;
        const long settle = req->hasArg("settle") ? req->arg("settle").toInt() : 0;
        controller.getClientController()->simulateControllerRestart(static_cast<uint32_t>(down > 0 ? down : 0),
                                                                    static_cast<uint32_t>(settle > 0 ? settle : 0));
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/controller/error", [](AsyncWebServerRequest *req) {
        const long code = req->arg("code").toInt();
        if (req->method() != HTTP_POST || !req->hasArg("code") || code < 0) {
            req->send(400, "text/plain", "POST /sim/controller/error?code=N (0 clears)\n");
            return;
        }
        controller.getClientController()->simulateControllerError(static_cast<int>(code));
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/controller/autotune", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST || !req->hasArg("step")) {
            req->send(400, "text/plain", "POST /sim/controller/autotune?step=0|1\n");
            return;
        }
        controller.getClientController()->simulateAutotuneResult(req->arg("step").toInt() != 0);
        req->send(200, "text/plain", "ok\n");
    });
    // Fork: drive the screen without a window, to try a layout and take pictures of it (the wide display, #372).
    //   POST /sim/tap?x=100&y=50               a touch at that point of the screen
    //   POST /sim/tap?x=100&y=50&tox=300&toy=50  a swipe from there to (tox, toy)
    //   ...&reads=N                            pressed for N reads of the input (30 ms each), 2 for a tap
    //   POST /sim/screenshot                   the screen as a BMP, in the response
    // The picture goes through a fixed file in the simulator's folder: a path from the caller would let any web page
    // open in a browser overwrite a file of the user's.
    gm_web_sim_route("/sim/tap", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST || !req->hasArg("x") || !req->hasArg("y")) {
            req->send(400, "text/plain", "POST /sim/tap?x=N&y=N[&tox=N&toy=N]\n");
            return;
        }
        const int x = req->arg("x").toInt();
        const int y = req->arg("y").toInt();
        SdlDriver::getInstance()->tap(x, y, req->hasArg("tox") ? req->arg("tox").toInt() : x,
                                      req->hasArg("toy") ? req->arg("toy").toInt() : y,
                                      req->hasArg("reads") ? req->arg("reads").toInt() : 0);
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/screenshot", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST) {
            req->send(400, "text/plain", "POST /sim/screenshot\n");
            return;
        }
        static const char *const SHOT = "sim-screenshot.bmp";
        if (!SdlDriver::getInstance()->screenshot(SHOT)) {
            req->send(500, "text/plain", String("screenshot failed: ") + SDL_GetError() + "\n");
            return;
        }
        std::ifstream file(SHOT, std::ios::binary);
        const std::vector<uint8_t> bmp((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        req->send(req->beginResponse(200, "image/bmp", bmp.data(), bmp.size()));
    });
#ifdef GM_SIM_WIDE_PANEL
    // Fork (#629): what the panel showed while the display's own driver moved pictures on it.
    //   POST /sim/panel/record?on=1            keeps every picture the panel shows from now on; on=0 stops
    //   GET  /sim/panel/record                 the pictures: for each the time in ms (4 bytes), then every fourth pixel of
    //                                          every fourth row, 16 bits each
    gm_web_sim_route("/sim/panel/record", [](AsyncWebServerRequest *req) {
        SdlDriver *panel = SdlDriver::getInstance();
        if (req->method() == HTTP_POST) {
            panel->panelRecord(req->arg("on").toInt() != 0);
            req->send(200, "text/plain", "ok\n");
            return;
        }
        const std::vector<uint8_t> &pictures = panel->panelRecording();
        req->send(req->beginResponse(200, "application/octet-stream", pictures.data(), pictures.size()));
    });
#endif
#if defined(GM_WIDE_UI) && defined(GM_DRINKS)
    //   GET  /sim/screen                       "screen=N covered=0|1": the EEZ screen, and whether a drinks screen hides it
    gm_web_sim_route("/sim/screen", [](AsyncWebServerRequest *req) {
        DefaultUI *ui = controller.getUI();
        if (ui == nullptr) {
            req->send(503, "text/plain", "no UI yet\n");
            return;
        }
        req->send(200, "text/plain",
                  String("screen=") + static_cast<int>(ui->getCurrentScreen()) +
                      " covered=" + (ui->drinksCoverScreen() ? "1" : "0") + "\n");
    });
    //   POST /sim/group?state=warming&held=0&boost=90  the group warm-up's state as the drinks screens see it
    //   (unknown, warming or warm; held: shots held; boost: the boost's seconds left; temp: the group's estimate, shown C);
    //   state=off ends the override
    gm_web_sim_route("/sim/group", [](AsyncWebServerRequest *req) {
        const String state = req->arg("state");
        if (req->method() != HTTP_POST || state.isEmpty()) {
            req->send(400, "text/plain",
                      "POST /sim/group?state=off|unknown|warming|warm[&held=0|1][&boost=s][&warm=s][&temp=C]\n");
            return;
        }
        group_view::SimOverride &o = group_view::simOverride();
        o.set = state != "off";
        o.view.group = state == "warming" ? group_view::GroupView::Group::Warming
                       : state == "warm"  ? group_view::GroupView::Group::Warm
                                          : group_view::GroupView::Group::Unknown;
        o.view.held = req->arg("held").toInt() != 0;
        o.view.boostSecondsLeft = static_cast<uint32_t>(req->arg("boost").toInt());
        o.view.boosting = o.view.boostSecondsLeft > 0;
        o.view.warmSecondsLeft = static_cast<uint32_t>(req->arg("warm").toInt());
        o.view.groupTempC = req->hasArg("temp") ? req->arg("temp").toFloat() : -1.0f;
        req->send(200, "text/plain", "ok\n");
    });
    //   POST /sim/clock?after=5                the clock shows after 5 s without use; after=0 restores the ten minutes
    gm_web_sim_route("/sim/clock", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST || !req->hasArg("after")) {
            req->send(400, "text/plain", "POST /sim/clock?after=s\n");
            return;
        }
        const long seconds = req->arg("after").toInt();
        idle_clock::simShowAfterMs() = seconds > 0 ? static_cast<uint32_t>(seconds) * 1000u : idle_clock::kShowAfterMs;
        req->send(200, "text/plain", "ok\n");
    });
    //   POST /sim/descale?soak=5               the drinks descale's soaks shortened to 5 s; soak=0 restores them
    gm_web_sim_route("/sim/descale", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST || !req->hasArg("soak")) {
            req->send(400, "text/plain", "POST /sim/descale?soak=s\n");
            return;
        }
        descale_plan::simSoakSeconds() = req->arg("soak").toFloat();
        req->send(200, "text/plain", "ok\n");
    });
#endif
    //   POST /sim/boiler?temp=112&hold=1       the mock's boiler at 112 C (raw, before the Temperature Offset), held there
    //   with hold=1, else left to the model; the answer says whether the module checks the boiler before a shot
    gm_web_sim_route("/sim/boiler", [](AsyncWebServerRequest *req) {
        const float temp = req->arg("temp").toFloat();
        if (req->method() != HTTP_POST || !(temp > 0.0f)) {
            req->send(400, "text/plain", "POST /sim/boiler?temp=C[&hold=0|1]\n");
            return;
        }
        controller.getClientController()->simulateBoilerTemperature(temp, req->arg("hold").toInt() != 0);
#ifdef GM_BREW_GUARD
        req->send(200, "text/plain", "guard=1\n");
#else
        req->send(200, "text/plain", "guard=0\n");
#endif
    });
    //   POST /sim/pressure?bar=3.3&hold=1      the mock's pressure reading at 3.3 bar, held there with hold=1, else left
    //   to the model again (#86: the pressure a steam wand leaves in the boiler)
    gm_web_sim_route("/sim/pressure", [](AsyncWebServerRequest *req) {
        if (req->method() != HTTP_POST || !req->hasArg("bar")) {
            req->send(400, "text/plain", "POST /sim/pressure?bar=BAR[&hold=0|1]\n");
            return;
        }
        controller.getClientController()->simulatePressure(req->arg("bar").toFloat(), req->arg("hold").toInt() != 0);
        req->send(200, "text/plain", "ok\n");
    });
    //   POST /sim/shot-file?open=3000          the next shot log takes 3 s to open (#648)
    gm_web_sim_route("/sim/shot-file", [](AsyncWebServerRequest *req) {
        const long ms = req->arg("open").toInt();
        if (req->method() != HTTP_POST || !req->hasArg("open") || ms < 0) {
            req->send(400, "text/plain", "POST /sim/shot-file?open=ms\n");
            return;
        }
        gm_sim_slow_shot_file(static_cast<uint32_t>(ms));
        req->send(200, "text/plain", "ok\n");
    });
    gm_web_sim_route("/sim/controller/heater", [](AsyncWebServerRequest *req) {
        req->send(200, "text/plain", controller.getClientController()->lastBoilerStepResponse() + "\n");
    });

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
    bool shotTaken = false;

    while (!drv->shouldQuit()) {
        gm_sim_wait_for_go();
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

        if (shotPath && !shotTaken && millis() - start >= shotDelayMs) {
            drv->screenshot(shotPath);
            shotTaken = true;
            break;
        }
        delay(5);
    }
    return 0;
}
