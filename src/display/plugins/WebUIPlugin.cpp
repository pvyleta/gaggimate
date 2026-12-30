#include "WebUIPlugin.h"
#include <DNSServer.h>
#include <LittleFS.h>
#include <SD_MMC.h>
#include <algorithm>
#include <display/core/Controller.h>
#include <display/core/MachineProfileStore.h>
#include <display/core/MachineProfiles.h>
#include <display/core/ProfileImage.h>
#include <display/core/ProfileManager.h>
#include <display/models/profile.h>
#include <display/plugins/BLEScalePlugin.h>
#include <display/plugins/ShotHistoryPlugin.h>
#include <display/util/BoilerStepText.h>
#include <display/util/CaptivePortal.h>
#include <display/util/IdleTurn.h>
#include <display/webassets/web_ui_manifest.h>
#include <esp32-hal-psram.h>
#include <esp_core_dump.h>
#include <esp_err.h>
#include <esp_freertos_hooks.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <mbedtls/platform.h>
#include <vector>
#include <version.h>
#ifdef GM_DRINKS
#include <DescalePlan.h>
#endif

static WebUIPlugin *g_webUIPlugin = nullptr;

// The idle task of the core that AsyncTCP, lwIP and Wi-Fi run on.
static IdleTurn idleTurn;
static bool idleTurnWatched = false;

// Route mbedTLS allocations to PSRAM.
static void *mbedtlsPsramCalloc(size_t n, size_t size) { // NOSONAR
    void *p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == nullptr) {
        p = heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    return p;
}
static void mbedtlsPsramFree(void *p) { heap_caps_free(p); } // NOSONAR

WebUIPlugin::WebUIPlugin() : server(80) { g_webUIPlugin = this; }

void WebUIPlugin::setup(Controller *_controller, PluginManager *_pluginManager) {
    // Redirect mbedTLS allocations to PSRAM before any TLS (OTA) handshake runs, so the
    // ~32 KB handshake buffers don't exhaust the scarce internal-DRAM pool. See mbedtlsPsramCalloc.
    (void)mbedtls_platform_set_calloc_free(mbedtlsPsramCalloc, mbedtlsPsramFree);
    this->controller = _controller;
    this->profileManager = _controller->getProfileManager();
    this->pluginManager = _pluginManager;
    this->ota = new GitHubOTA(
        BUILD_GIT_VERSION, controller->getSystemInfo().version,
        RELEASE_URL + (controller->getSettings().getOTAChannel() == "latest" ? "latest" : "tag/nightly"),
        [this](uint8_t phase) {
            pluginManager->trigger("ota:update:phase", "phase", phase);
            updateOTAProgress(phase, 0);
        },
        [this](uint8_t phase, int progress) {
            pluginManager->trigger("ota:update:progress", "progress", progress);
            updateOTAProgress(phase, progress);
        },
        OTA_DISPLAY_FIRMWARE, OTA_DISPLAY_FILESYSTEM, "board-firmware.bin");
    pluginManager->on("controller:wifi:connect", [this](Event const &event) {
        apMode = event.getInt("AP");
        if (!apMode && dnsServer != nullptr) { // the access point closed, and its captive portal with it
            dnsServer->stop();
            dnsServer.reset();
        }
#ifdef GM_OTA_CHECK_RETRY
        // Here, not in start(): start() returns early once the server runs, and a reconnect must restart the retries.
        updateCheck.networkUp(millis(), !ota->getCurrentVersion().isEmpty());
#endif
        start();
        // Here, not in start(), which returns early when the server already ran on a home Wi-Fi that was then lost.
        if (apMode && dnsServer == nullptr) {
            dnsServer = std::make_unique<DNSServer>();
            dnsServer->setTTL(3600);
            dnsServer->start(53, "*", WIFI_AP_IP);
            ESP_LOGI("WebUIPlugin", "Started catchall DNS for captive portal");
        }
    });
    // Intentionally do NOT stop the server on a WiFi disconnect: the listen
    // socket survives a reconnect, and tearing it down only to rebind moments
    // later races AsyncTCP's async close (bind: -8) and churns sockets in the
    // recovery path. The server keeps listening; clients reconnect on their own.
    pluginManager->on("controller:wifi:disconnect", [this](Event const &) {
        wsHandler.cleanupClients(); // drop dead websocket clients; keep the listener up
    });
    pluginManager->on("controller:ready", [this](Event const &) {
        ota->setControllerVersion(controller->getSystemInfo().version);
        ota->init();
    });
    wsHandler.setup(controller, pluginManager);
    wsHandler.registerRequestHandler("req:identity", [this](uint32_t clientId, JsonDocument &request) {
        JsonDocument response(&psramAllocator);
        response["tp"] = "res:identity";
        if (request["rid"].is<const char *>())
            response["rid"] = request["rid"];
        if (const char *id = controller->getDeviceId())
            response["deviceId"] = id;
        else
            response["error"] = "device_identity_unavailable";
        wsHandler.sendJson(clientId, response);
    });
    wsHandler.onOtaSettings([this](JsonDocument &request) { handleOTASettings(request); });
    wsHandler.onOtaStart([this](JsonDocument &request) { handleOTAStart(request); });
    wsHandler.setUpdateAvailableProvider([this] { return ota->isUpdateAvailable() || ota->isUpdateAvailable(true); });

    setupServer();
}

void WebUIPlugin::loop() {
    if (restartRequested && millis() - restartRequestedAt >= RESTART_DELAY) {
        ESP.restart();
    }
    // An update waits until a running check has ended and its result is taken: the two never compete for memory, and the
    // update installs the release that the check found.
    const bool checking = checkState != CheckState::Idle;
#ifdef GM_OTA_INSTALL_TAG
    if (tagRequested && !checking) {
        installRequestedTag();
    }
#endif
    if (updating && !checking) {
#ifndef GM_OTA_START_GATE // startUpdate() has raised it already
        // Pass which component is being flashed: a controller update streams the
        // firmware over the controller link (BLE wants low latency), a display update
        // is over Wi-Fi (wants BLE to stay out of the radio's way). "" = both.
        pluginManager->trigger("ota:update:start", "component", updateComponent);
#else
        // startUpdate() set Standby; the download blocks this loop, which sends the mode, until the module restarts.
        wsHandler.publishStateNow();
#endif
        ota->update(OTA_CONTROLLER_UPDATES_ENABLED && updateComponent != "display", updateComponent != "controller",
                    controller->getClientController()->getOtaSender());
#ifdef GM_OTA_START_GATE
        releaseUpdate();
#else
        pluginManager->trigger("ota:update:end");
#endif
        updating = false;
    }
    if (!serverRunning) {
        return;
    }
    if (checkState == CheckState::Done) {
        finishUpdateCheck();
    }
    // Read after finishUpdateCheck(), which stamps the check's end: an earlier time would count as 49 days past it.
    const unsigned long now = millis();
    // Start no update check while a process is active: a brew/steam/grind must not compete
    // with its TLS handshake for memory. isActive() is the reliable "a process is running" signal. Subtraction
    // (not now > last + interval) keeps the interval check millis()-rollover-safe.
#ifdef GM_OTA_CHECK_RETRY
    const bool checkDue = updateCheck.due(now);
#else
    const bool checkDue = lastUpdateCheck == 0 || now - lastUpdateCheck > UPDATE_CHECK_INTERVAL;
#endif
    if (checkState == CheckState::Idle && !controller->isActive() && (checkRequested || checkDue)) {
        startUpdateCheck();
    }
    if (storageChanged.exchange(false))
        sendOTAStatus();
    wsHandler.loop(now);
    if (now > lastDns + DNS_PERIOD && dnsServer != nullptr) {
        lastDns = now;
        dnsServer->processNextRequest();
    }
}

// Linear lookup over the embedded asset table (~60 entries) — a couple of
// strcmps per request, negligible next to the network round-trip.
static const WebAsset *findWebAsset(const String &path) {
    for (size_t i = 0; i < WEB_ASSETS_COUNT; i++) {
        if (path == WEB_ASSETS[i].path) {
            return &WEB_ASSETS[i];
        }
    }
    return nullptr;
}

void WebUIPlugin::serveWebAsset(AsyncWebServerRequest *request) {
    if (apMode && captive_portal::isForeignHost(request->host().c_str())) {
        request->redirect(LOCAL_URL);
        return;
    }
    String path = request->url();
    if (path.isEmpty() || path == "/") {
        path = WEB_UI_INDEX_PATH;
    }

    const WebAsset *asset = findWebAsset(path);
    if (asset == nullptr && !path.startsWith("/assets/")) {
        // SPA client-side routes (e.g. /settings, /profiles) aren't real files —
        // fall back to index.html. A miss under /assets/ is a genuine 404, not a
        // route, so it is not rewritten.
        asset = findWebAsset(WEB_UI_INDEX_PATH);
    }
    if (asset == nullptr) {
        request->send(404, "text/plain", "Not found");
        return;
    }

    // Serve straight from the memory-mapped flash blob — no copy into RAM, no
    // filesystem read. Before each piece it lets an overdue idle task run (IdleTurn.h).
    AsyncWebServerResponse *response = request->beginResponse(
        asset->contentType, asset->length, [asset](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
            if (idleTurnWatched)
                idleTurn.wait(millis, [] { vTaskDelay(1); });
            const size_t length = std::min<size_t>(maxLen, asset->length - index);
            memcpy(buffer, gWebUiBlobStart + asset->offset + index, length);
            return length;
        });
    if (asset->gzip) {
        response->addHeader("Content-Encoding", "gzip");
    }
    // Content-hashed build assets (/assets/<hash>.js) never change for a given URL — cache them forever. index.html and
    // other unhashed files must revalidate so a new build is picked up after an update. [GM-83]
    if (path.startsWith("/assets/")) {
        response->addHeader("Cache-Control", "public, max-age=31536000, immutable");
    } else {
        response->addHeader("Cache-Control", "no-cache");
    }
    request->send(response);
}

void WebUIPlugin::setupServer() {
    idleTurn.taken(millis());
    idleTurnWatched = esp_register_freertos_idle_hook_for_cpu(
                          [] {
                              idleTurn.taken(millis());
                              return true; // not again before the next interrupt
                          },
                          0) == ESP_OK;
    server.on("/connecttest.txt", [](AsyncWebServerRequest *request) {
        request->redirect("http://logout.net");
    }); // windows 11 captive portal workaround
    server.on("/wpad.dat", [](AsyncWebServerRequest *request) {
        request->send(404);
    }); // Honestly don't understand what this is but a 404 stops win 10 keep calling this repeatedly and panicking the esp32
        // :)
    server.on("/generate_204",
              [](AsyncWebServerRequest *request) { request->redirect(LOCAL_URL); }); // android captive portal redirect
    server.on("/redirect", [](AsyncWebServerRequest *request) { request->redirect(LOCAL_URL); });            // microsoft redirect
    server.on("/hotspot-detect.html", [](AsyncWebServerRequest *request) { request->redirect(LOCAL_URL); }); // apple call home
    server.on("/canonical.html",
              [](AsyncWebServerRequest *request) { request->redirect(LOCAL_URL); });       // firefox captive portal call home
    server.on("/success.txt", [](AsyncWebServerRequest *request) { request->send(200); }); // firefox captive portal call home
    server.on("/ncsi.txt", [](AsyncWebServerRequest *request) { request->redirect(LOCAL_URL); }); // windows call home
    server.on("/api/settings", [this](AsyncWebServerRequest *request) { handleSettings(request); });
    server.on("/api/status", [this](AsyncWebServerRequest *request) {
        AsyncResponseStream *response = request->beginResponseStream("application/json");
        JsonDocument doc(&psramAllocator);
        doc["mode"] = controller->getMode();
        doc["tt"] = controller->getTargetTemp();
        doc["ct"] = controller->getCurrentTemp();
        serializeJson(doc, *response);
        request->send(response);
    });
    // Routes of other plugins (the fork's controller log): they listen and add them to this server.
    Event serverSetup;
    serverSetup.id = "webui:server:setup";
    serverSetup.setPointer("server", &server);
    pluginManager->trigger(serverSetup);
    server.on("/api/scales/list", [this](AsyncWebServerRequest *request) { handleBLEScaleList(request); });
    server.on("/api/scales/connect", [this](AsyncWebServerRequest *request) { handleBLEScaleConnect(request); });
    server.on("/api/scales/scan", [this](AsyncWebServerRequest *request) { handleBLEScaleScan(request); });
    server.on("/api/scales/info", [this](AsyncWebServerRequest *request) { handleBLEScaleInfo(request); });
    server.on("/api/scales/forget", [this](AsyncWebServerRequest *request) { handleBLEScaleForget(request); });
    FS *fs = &LittleFS;
    if (controller->isSDCard()) {
        fs = &SD_MMC;
    }
    machineProfiles = new MachineProfileStore(*fs);
    server.on("/api/machine-profiles", [this](AsyncWebServerRequest *request) { handleMachineProfiles(request); });
    server
        .on(AsyncURIMatcher::prefix("/api/history/"), HTTP_ANY,
            [](AsyncWebServerRequest *request) { request->send(503, "text/plain", "Update in progress"); })
        .setFilter([this](AsyncWebServerRequest *) { return controller->isUpdating(); });
    server.serveStatic("/api/history/", *fs, "/h/").setCacheControl("no-store");
    server.on("/api/history/index.bin", HTTP_GET, [this, fs](AsyncWebServerRequest *request) {
        // Serve the binary index file directly
        if (fs->exists("/h/index.bin")) {
            request->send(*fs, "/h/index.bin", "application/octet-stream");
        } else {
            request->send(404, "text/plain", "Index not found");
        }
    });
    server.on("/api/history/recent.bin", HTTP_GET, [this](AsyncWebServerRequest *request) {
        // The most recent non-deleted shots, newest first, as a regular shot
        // index (SIDX header + entries) — same binary format as index.bin,
        // just truncated, so clients reuse the index.bin parser.
        constexpr long MAX_RECENT_LIMIT = 50;
        long limit = 8;
        if (request->hasArg("limit")) {
            limit = constrain(request->arg("limit").toInt(), 1L, MAX_RECENT_LIMIT);
        }

        auto *entries = static_cast<ShotIndexEntry *>(ps_malloc(limit * sizeof(ShotIndexEntry)));
        if (entries == nullptr) {
            request->send(500, "text/plain", "Out of memory");
            return;
        }
        size_t count = ShotHistory.readRecentEntries(entries, limit);

        ShotIndexHeader header{};
        header.magic = SHOT_INDEX_MAGIC;
        header.version = SHOT_INDEX_VERSION;
        header.entrySize = SHOT_INDEX_ENTRY_SIZE;
        header.entryCount = count;
        header.nextId = 0; // meaningless for a partial view

        AsyncResponseStream *response = request->beginResponseStream("application/octet-stream");
        response->addHeader("Cache-Control", "no-store");
        response->write(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
        response->write(reinterpret_cast<const uint8_t *>(entries), count * sizeof(ShotIndexEntry));
        free(entries);
        request->send(response);
    });
    server.on("/api/core-dump", HTTP_GET, [this](AsyncWebServerRequest *request) { handleCoreDumpDownload(request); });
    server.on(
        "/api/profiles/image", HTTP_ANY, [this](AsyncWebServerRequest *request) { handleProfileImage(request); }, nullptr,
        [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
            handleProfileImageBody(request, data, len, index, total);
        });
    // The web UI is embedded in firmware flash and served from the memory-mapped blob (see serveWebAsset). It is no
    // longer in LittleFS, so OTA never touches the partition holding profiles/shots. The catch-all onNotFound handles
    // every path not claimed by an explicit server.on()/api route above. [GM-106]
    server.onNotFound([this](AsyncWebServerRequest *request) { serveWebAsset(request); });
    wsHandler.attach(server);
}

void WebUIPlugin::start() {
    if (serverRunning) {
        // Already listening. The 0.0.0.0:80 listen socket survives a WiFi
        // reconnect, so re-running end()+begin() only races AsyncTCP's async
        // socket close and fails to rebind ("bind: -8, port in use"). A transient
        // STA reconnect needs nothing done here.
        return;
    }
    if (!pluginHooksRegistered) {
        // Fired here, not in setup(), so plugins set up after this one still get to register before the server listens
        Event serverEvent;
        serverEvent.id = "webui:server:register";
        serverEvent.setPointer("server", &server);
        pluginManager->trigger(serverEvent);
        Event wsEvent;
        wsEvent.id = "webui:ws:register";
        wsEvent.setPointer("ws", &wsHandler);
        pluginManager->trigger(wsEvent);
        pluginHooksRegistered = true;
    }
    server.begin();
    ESP_LOGI("WebUIPlugin", "Started webserver");
#ifndef GM_OTA_CHECK_RETRY // the Wi-Fi connect handler starts updateCheck
    lastUpdateCheck = millis();
#endif
    serverRunning = true;
}

void WebUIPlugin::stop() {
    if (!serverRunning)
        return;
    wsHandler.closeAll();
    server.end();
    if (dnsServer != nullptr) {
        dnsServer->stop();
        dnsServer.reset();
    }
    serverRunning = false;
    ESP_LOGI("WebUIPlugin", "WebUIPlugin stopped (wifi disconnected)");
}

void WebUIPlugin::handleOTASettings(JsonDocument &request) {
    if (request["update"].as<bool>()) {
        if (!request["channel"].isNull()) {
            controller->getSettings().setOTAChannel(request["channel"].as<String>() == "latest" ? "latest" : "nightly");
            ota->setReleaseUrl(RELEASE_URL + (controller->getSettings().getOTAChannel() == "latest" ? "latest" : "tag/nightly"));
            checkRequested = true; // after the URL: loop() clears it before it reads the URL
        }
    }
    updateOTAStatus("Checking...");
}

void WebUIPlugin::handleOTAStart(JsonDocument &request) {
#ifdef GM_OTA_INSTALL_TAG
    // A request that names a tag installs that tag or nothing: it must never fall through to the latest release.
    if (!request["tag"].isNull()) {
        const String tag = request["tag"].as<String>();
        const String rid = request["rid"] | "";
        if (!gm_ota::isInstallableTag(tag.c_str())) {
            refuseTag(tag, rid, "not a tag the download URL can take");
        } else if (updating || tagRequested || controller->isUpdating() || !UpdateClaim::take()) {
            refuseTag(tag, rid, "another update is under way");
        } else {
            // Reserved here, on the task that handles every WebSocket request: no mode change from one is half way through,
            // and every later one finds the machine updating and is refused, as is the start of a process.
            pluginManager->trigger("ota:update:start", "component", "display");
            if (tagInstallAllowed()) {
                updateTag = tag;
                updateRid = rid;
                tagRequested = true;
            } else {
                pluginManager->trigger("ota:update:end");
                UpdateClaim::release();
                refuseTag(tag, rid, "the machine is not idle in Standby");
            }
        }
        return;
    }
    if (tagRequested) {
        ESP_LOGW("WebUIPlugin", "An install by tag is under way; ignoring the update request");
        return;
    }
#endif
#ifdef GM_OTA_NO_CONTROLLER_UPDATE
    // Refuse a controller-only request outright; "" (both) still reaches the display, because
    // GitHubOTA::update() leaves the controller out.
    if (request["cp"].is<String>() && request["cp"].as<String>() == "controller") {
        ESP_LOGW("WebUIPlugin", "Controller updates are disabled in this build; ignoring the request");
        return;
    }
#endif
#ifdef GM_OTA_START_GATE
    if (!startUpdate(request["cp"] | "", request["rid"] | "")) {
        return;
    }
#endif
    updating = true;
    if (request["cp"].is<String>()) {
        updateComponent = request["cp"].as<String>();
    } else {
        updateComponent = "";
    }
}

#ifdef GM_OTA_START_GATE
// Runs on the task that handles every WebSocket request, so no mode change from one is half way through. The update is
// reserved before the machine is looked at: from then on it reads "updating" and no process or autotune can start
// (Controller::isReady()), so the look below sees every one that started before. Refused, it leaves the machine as it was.
bool WebUIPlugin::startUpdate(const String &component, const String &rid) {
    const bool otherUpdate = !takeUpdate(component);
    // The same parts loop() passes to ota->update(): a stale page, the app or a script can ask when nothing is offered.
    const bool offered =
        ota_start_gate::offered(OTA_CONTROLLER_UPDATES_ENABLED && component != "display", ota->isUpdateAvailable(true),
                                component != "controller", ota->isUpdateAvailable(false));
    const ota_start_gate::Refusal refusal =
        ota_start_gate::refusal(otherUpdate, controller->isActive(), controller->isAutotuning(), offered);
    if (refusal != ota_start_gate::Refusal::None) {
        if (!otherUpdate) {
            releaseUpdate();
        }
        refuseUpdate(component, rid, ota_start_gate::reason(refusal));
        return false;
    }
    // Standby before the download: the heater's target drops, and the module restarts into Standby anyway.
    controller->onOTAUpdate();
    return true;
}

// False if another update holds the module. Otherwise the update is this request's, raised as ota:update:start.
bool WebUIPlugin::takeUpdate(const String &component) {
    if (updating || controller->isUpdating()) {
        return false;
    }
#ifdef GM_OTA_INSTALL_TAG
    // The other writers (UpdateClaim.h): an install by tag, and the controller update at start.
    if (tagRequested || !UpdateClaim::take()) {
        return false;
    }
#endif
    pluginManager->trigger("ota:update:start", "component", component);
    return true;
}

void WebUIPlugin::releaseUpdate() {
    pluginManager->trigger("ota:update:end");
#ifdef GM_OTA_INSTALL_TAG
    UpdateClaim::release();
#endif
}

// To every client: req:ota-start has no answer of its own. The request's id, if it had one, tells its sender it is meant.
void WebUIPlugin::refuseUpdate(const String &component, const String &rid, const char *reason) {
    ESP_LOGW("WebUIPlugin", "Not starting the update: %s", reason);
    JsonDocument doc(&psramAllocator);
    doc["tp"] = "evt:ota-refused";
    doc["cp"] = component;
    doc["rid"] = rid;
    doc["reason"] = reason;
    wsHandler.broadcastJson(doc);
}
#endif

#ifdef GM_OTA_INSTALL_TAG
// A refusal carries its request's id, so that no other client takes it for the end of its own install.
void WebUIPlugin::refuseTag(const String &tag, const String &rid, const char *reason) {
    ESP_LOGW("WebUIPlugin", "Not installing '%s': %s", tag.c_str(), reason);
    JsonDocument doc(&psramAllocator);
    doc["tp"] = "evt:ota-refused";
    doc["tag"] = tag;
    doc["rid"] = rid;
    doc["reason"] = reason;
    wsHandler.broadcastJson(doc);
}

// "updating" is this install's own reservation by now, so it is not asked about.
bool WebUIPlugin::tagInstallAllowed() const {
    return gm_ota::installAllowed(controller->getMode() == MODE_STANDBY, controller->isActive(), controller->isAutotuning(),
                                  false);
}

void WebUIPlugin::installRequestedTag() {
    // Once more, on the main task right before the write: a button, a schedule or another plugin can have changed the mode
    // from outside the WebSocket.
    if (tagInstallAllowed()) {
        ESP_LOGI("WebUIPlugin", "Installing %s", updateTag.c_str());
        ota->installDisplay(RELEASE_URL + "download/" + updateTag + "/"); // returns only when the install failed
    } else {
        refuseTag(updateTag, updateRid, "the machine is not idle in Standby");
    }
    pluginManager->trigger("ota:update:end");
    UpdateClaim::release();
    tagRequested = false;
}
#endif

// Booleans are only touched when present, so a partial POST keeps the rest (GM-214).
static void writeMachineHardware(JsonObject object, const gm::MachineHardwareSettings &value) {
    object["ntcBrewNominalResistance"] = value.ntc_brew_nominal_resistance;
    object["ntcBrewSeriesResistance"] = value.ntc_brew_series_resistance;
    object["ntcBrewSupplyVoltage"] = value.ntc_brew_supply_voltage;
    object["ntcBrewBeta"] = value.ntc_brew_beta;
    object["ntcSteamNominalResistance"] = value.ntc_steam_nominal_resistance;
    object["ntcSteamSeriesResistance"] = value.ntc_steam_series_resistance;
    object["ntcSteamSupplyVoltage"] = value.ntc_steam_supply_voltage;
    object["ntcSteamBeta"] = value.ntc_steam_beta;
    object["tankLevelEnabled"] = value.tank_level_enabled;
    object["steamLevelEnabled"] = value.steam_level_enabled;
    object["steamLevelDebounceChecks"] = value.steam_level_debounce_checks;
}

static bool parseBoolArg(const String &value) {
    return !(value.isEmpty() || value == "0" || value.equalsIgnoreCase("false") || value.equalsIgnoreCase("off"));
}

void WebUIPlugin::handleMachineProfiles(AsyncWebServerRequest *request) {
    if (controller->isUpdating()) {
        request->send(503, "application/json", "{\"error\":\"Update in progress\"}");
        return;
    }
    JsonDocument doc(&psramAllocator);
    String error;
    bool ok = false;
    int status = 400;
    if (request->method() == HTTP_GET) {
        if (request->hasArg("id")) {
            ok = loadBuiltinMachineProfile(request->arg("id"), doc) || machineProfiles->load(request->arg("id"), doc, error);
            status = 404;
        } else {
            ok = machineProfiles->list(doc.to<JsonArray>(), error);
            if (ok)
                addBuiltinMachineProfiles(doc.as<JsonArray>());
            status = 500;
        }
    } else if (request->method() == HTTP_POST && request->hasArg("profile")) {
        const String raw = request->arg("profile");
        if (raw.length() > 3500 || deserializeJson(doc, raw))
            error = "Invalid machine profile JSON";
        else
            ok = machineProfiles->save(doc.as<JsonVariantConst>(), error, request->arg("replace") == "1");
    } else if (request->method() == HTTP_DELETE && request->hasArg("id")) {
        JsonDocument active(&psramAllocator);
        const String selection = controller->getSettings().getMachineProfileSelection();
        if (selection.length() && deserializeJson(active, selection))
            error = "Could not verify active machine profile";
        else if (active["id"].as<String>() == request->arg("id"))
            error = "Cannot delete the active machine profile";
        else
            ok = machineProfiles->remove(request->arg("id"), error);
        doc["ok"] = ok;
    } else
        error = "Invalid machine profile request";
    if (!ok) {
        doc.clear();
        doc["error"] = error;
    }
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    response->setCode(ok ? 200 : status);
    response->addHeader("Cache-Control", "no-store");
    serializeJson(doc, *response);
    request->send(response);
}

void WebUIPlugin::handleSettings(AsyncWebServerRequest *request) {
    const uint32_t previousHardwareHash = machineHardwareHash(controller->getSettings().getMachineHardware());
    // Dual-boiler fields are only exposed when the POST validator will accept them back.
    const bool hardwareSupported =
        controller->getSystemInfo().capabilities.dualBoiler && !controller->getSystemInfo().protocolMismatch;
    if (request->method() == HTTP_POST) {
        if (request->hasArg("setupStep")) {
            const String step = request->arg("setupStep");
            if (step != "machine" && step != "tests" && step != "plugins" && step != "wifi" && step != "done" &&
                step != "custom:plugins" && step != "custom:wifi" && step != "custom:done") {
                request->send(400, "application/json", "{\"error\":\"Invalid setup step\"}");
                return;
            }
        }
        String profileError;
        if (!validateMachineProfileRequest(request, controller->getSystemInfo(), hardwareSupported, profileError)) {
            JsonDocument failure;
            failure["error"] = profileError;
            String body;
            serializeJson(failure, body);
            request->send(400, "application/json", body);
            return;
        }
        bool hardwareRequest = false;
        JsonDocument currentHardware;
        writeMachineHardware(currentHardware.to<JsonObject>(), controller->getSettings().getMachineHardware());
        for (auto field : currentHardware.as<JsonObject>()) {
            if (!request->hasArg(field.key().c_str()))
                continue;
            const String raw = request->arg(field.key().c_str());
            hardwareRequest |= field.value().is<bool>() ? parseBoolArg(raw) != field.value().as<bool>()
                                                        : std::fabs(raw.toFloat() - field.value().as<float>()) > 0.000001f;
        }
        const auto &currentSettings = controller->getSettings();
        const bool refillRequest =
            (request->hasArg("steamRefillMode") &&
             request->arg("steamRefillMode").toInt() != currentSettings.getSteamRefillMode()) ||
            (request->hasArg("steamRefillPostClearSeconds") &&
             request->arg("steamRefillPostClearSeconds").toInt() != currentSettings.getSteamRefillPostClearSeconds());
        const bool profileChanged =
            request->hasArg("machineProfileSelection") &&
            request->arg("machineProfileSelection") != controller->getSettings().getMachineProfileSelection();
        if ((profileChanged || hardwareRequest || refillRequest) &&
            (controller->isActive() || controller->isUpdating() || controller->isAutotuning())) {
            request->send(409, "application/json",
                          "{\"error\":\"Stop the current process before applying a machine configuration\"}");
            return;
        }
        if (profileChanged || hardwareRequest || refillRequest)
            controller->activateStandby();
        bool saved = false;
        controller->getSettings().batchUpdate([request, &saved, &profileError](Settings *settings) {
            if (request->hasArg("machineProfileSelection") &&
                !settings->setMachineProfileSelection(request->arg("machineProfileSelection"))) {
                profileError = "Could not create machine profile reference; previous selection retained";
                return;
            }
            if (request->hasArg("ntcBrewNominalResistance"))
                settings->setNtcBrewNominalResistance(request->arg("ntcBrewNominalResistance").toFloat());
            if (request->hasArg("ntcBrewSeriesResistance"))
                settings->setNtcBrewSeriesResistance(request->arg("ntcBrewSeriesResistance").toFloat());
            if (request->hasArg("ntcBrewSupplyVoltage"))
                settings->setNtcBrewSupplyVoltage(request->arg("ntcBrewSupplyVoltage").toFloat());
            if (request->hasArg("ntcBrewBeta"))
                settings->setNtcBrewBeta(request->arg("ntcBrewBeta").toFloat());
            if (request->hasArg("ntcSteamNominalResistance"))
                settings->setNtcSteamNominalResistance(request->arg("ntcSteamNominalResistance").toFloat());
            if (request->hasArg("ntcSteamSeriesResistance"))
                settings->setNtcSteamSeriesResistance(request->arg("ntcSteamSeriesResistance").toFloat());
            if (request->hasArg("ntcSteamSupplyVoltage"))
                settings->setNtcSteamSupplyVoltage(request->arg("ntcSteamSupplyVoltage").toFloat());
            if (request->hasArg("ntcSteamBeta"))
                settings->setNtcSteamBeta(request->arg("ntcSteamBeta").toFloat());
            if (request->hasArg("tankLevelEnabled"))
                settings->setTankLevelEnabled(request->arg("tankLevelEnabled") == "1");
            if (request->hasArg("steamLevelEnabled"))
                settings->setSteamLevelEnabled(request->arg("steamLevelEnabled") == "1");
            if (request->hasArg("systemLedFunction"))
                settings->setSystemLedFunction(request->arg("systemLedFunction").toInt());
            if (request->hasArg("baristaLedFunction"))
                settings->setBaristaLedFunction(request->arg("baristaLedFunction").toInt());
            if (request->hasArg("systemLedBrightness"))
                settings->setSystemLedBrightness(request->arg("systemLedBrightness").toInt());
            if (request->hasArg("systemLedMinBrightness"))
                settings->setSystemLedMinBrightness(request->arg("systemLedMinBrightness").toInt());
            if (request->hasArg("systemLedCycleTimeMs"))
                settings->setSystemLedCycleTimeMs(request->arg("systemLedCycleTimeMs").toInt());
            if (request->hasArg("baristaLedBrightness"))
                settings->setBaristaLedBrightness(request->arg("baristaLedBrightness").toInt());
            if (request->hasArg("baristaLedMinBrightness"))
                settings->setBaristaLedMinBrightness(request->arg("baristaLedMinBrightness").toInt());
            if (request->hasArg("baristaLedCycleTimeMs"))
                settings->setBaristaLedCycleTimeMs(request->arg("baristaLedCycleTimeMs").toInt());
            if (request->hasArg("steamRefillMode"))
                settings->setSteamRefillMode(request->arg("steamRefillMode").toInt());
            if (request->hasArg("steamRefillPostClearSeconds"))
                settings->setSteamRefillPostClearSeconds(request->arg("steamRefillPostClearSeconds").toInt());
            if (request->hasArg("steamLevelDebounceChecks"))
                settings->setSteamLevelDebounceChecks(request->arg("steamLevelDebounceChecks").toInt());
            if (request->hasArg("defaultSteamMode"))
                settings->setDefaultSteamMode(request->arg("defaultSteamMode").toInt());
            if (request->hasArg("startupMode"))
                settings->setStartupMode(request->arg("startupMode") == "brew" ? MODE_BREW : MODE_STANDBY);
            if (request->hasArg("startupProfile"))
                settings->setStartupProfile(request->arg("startupProfile"));
            if (request->hasArg("targetSteamTemp"))
                settings->setTargetSteamTemp(request->arg("targetSteamTemp").toInt());
            if (request->hasArg("targetWaterTemp"))
                settings->setTargetWaterTemp(request->arg("targetWaterTemp").toInt());
            if (request->hasArg("temperatureOffset"))
                settings->setTemperatureOffset(request->arg("temperatureOffset").toInt());
            if (request->hasArg("pressureOffset"))
                settings->setPressureOffset(request->arg("pressureOffset").toFloat());
            if (request->hasArg("pressureScaling"))
                settings->setPressureScaling(request->arg("pressureScaling").toFloat());
            if (request->hasArg("scaleFactor1") || request->hasArg("scaleFactor2")) {
                float sf1 = settings->getScaleFactor1();
                float sf2 = settings->getScaleFactor2();
                if (request->hasArg("scaleFactor1")) {
                    sf1 = request->arg("scaleFactor1").toFloat();
                }
                if (request->hasArg("scaleFactor2")) {
                    sf2 = request->arg("scaleFactor2").toFloat();
                }
                settings->setScaleFactors(sf1, sf2);
            }
            if (request->hasArg("hardwareScaleSampleRateSps") || request->hasArg("hardwareScaleIdleAlpha") ||
                request->hasArg("hardwareScaleActiveAlpha")) {
                const uint16_t sampleRate = request->hasArg("hardwareScaleSampleRateSps")
                                                ? static_cast<uint16_t>(request->arg("hardwareScaleSampleRateSps").toInt())
                                                : settings->getHardwareScaleSampleRateSps();
                const float idleAlpha = request->hasArg("hardwareScaleIdleAlpha")
                                            ? request->arg("hardwareScaleIdleAlpha").toFloat()
                                            : settings->getHardwareScaleIdleAlpha();
                const float activeAlpha = request->hasArg("hardwareScaleActiveAlpha")
                                              ? request->arg("hardwareScaleActiveAlpha").toFloat()
                                              : settings->getHardwareScaleActiveAlpha();
                settings->setHardwareScaleConfiguration(sampleRate, idleAlpha, activeAlpha);
            }
            if (request->hasArg("preferredScaleSource"))
                settings->setPreferredScaleSource(request->arg("preferredScaleSource"));
            if (request->hasArg("heaterCoordinationEnabled"))
                settings->setHeaterCoordinationEnabled(parseBoolArg(request->arg("heaterCoordinationEnabled")));
            if (request->hasArg("heaterHandoverMs"))
                settings->setHeaterHandoverMs(request->arg("heaterHandoverMs").toInt());
            if (request->hasArg("steamPid"))
                settings->setSteamPid(request->arg("steamPid"));
            if (request->hasArg("pid"))
                settings->setPid(request->arg("pid"));
            if (request->hasArg("boilerStep") && BoilerStepText::valid(request->arg("boilerStep").c_str()))
                settings->setBoilerStepResponse(request->arg("boilerStep"));
            if (request->hasArg("pumpModelCoeffs"))
                settings->setPumpModelCoeffs(request->arg("pumpModelCoeffs"));
            if (request->hasArg("pumpSlipCoeffs"))
                settings->setPumpSlipCoeffs(request->arg("pumpSlipCoeffs"));
            if (request->hasArg("wifiSsid"))
                settings->setWifiSsid(request->arg("wifiSsid"));
            if (request->hasArg("mdnsName"))
                settings->setMdnsName(request->arg("mdnsName"));
            if (request->hasArg("wifiPassword") && request->arg("wifiPassword") != "---unchanged---")
                settings->setWifiPassword(request->arg("wifiPassword"));
            if (request->hasArg("apPassword") && request->arg("apPassword").length() >= WIFI_AP_PASSWORD_MIN_LENGTH)
                settings->setWifiApPassword(request->arg("apPassword"));
            if (request->hasArg("setupStep"))
                settings->setSetupStep(request->arg("setupStep"));
            if (request->hasArg("setupDone"))
                settings->setSetupDone(parseBoolArg(request->arg("setupDone")));
            if (request->hasArg("homekit"))
                settings->setHomekit(parseBoolArg(request->arg("homekit")));
            if (request->hasArg("boilerFillActive"))
                settings->setBoilerFillActive(parseBoolArg(request->arg("boilerFillActive")));
            if (request->hasArg("startupFillTime"))
                settings->setStartupFillTime(request->arg("startupFillTime").toInt() * 1000);
            if (request->hasArg("steamFillTime"))
                settings->setSteamFillTime(request->arg("steamFillTime").toInt() * 1000);
            if (request->hasArg("smartDoseActive"))
                settings->setSmartDoseActive(parseBoolArg(request->arg("smartDoseActive")));
            if (request->hasArg("smartDoseAutomagic"))
                settings->setSmartDoseAutomagic(parseBoolArg(request->arg("smartDoseAutomagic")));
            if (request->hasArg("dosingCupEnabled"))
                settings->setDosingCupEnabled(parseBoolArg(request->arg("dosingCupEnabled")));
            if (request->hasArg("portafilterEnabled"))
                settings->setPortafilterEnabled(parseBoolArg(request->arg("portafilterEnabled")));
            if (request->hasArg("portafilterScale"))
                settings->setPortafilterScale(request->arg("portafilterScale"));
            if (request->hasArg("smartDoseMode"))
                settings->setSmartDoseMode(request->arg("smartDoseMode"));
            if (request->hasArg("manualDoseScale"))
                settings->setManualDoseScale(request->arg("manualDoseScale"));
            if (request->hasArg("smartDoseScale"))
                settings->setSmartDoseScale(request->arg("smartDoseScale"));
            if (request->hasArg("smartGrindActive"))
                settings->setSmartGrindActive(parseBoolArg(request->arg("smartGrindActive")));
            if (request->hasArg("smartGrindIp"))
                settings->setSmartGrindIp(request->arg("smartGrindIp"));
            if (request->hasArg("smartGrindMode"))
                settings->setSmartGrindMode(request->arg("smartGrindMode").toInt());
            if (request->hasArg("mahlkonigActive"))
                settings->setMahlkonigActive(parseBoolArg(request->arg("mahlkonigActive")));
            if (request->hasArg("mahlkonigRecipeProfiles"))
                settings->setMahlkonigRecipeProfiles(request->arg("mahlkonigRecipeProfiles"));
            if (request->hasArg("homeAssistant"))
                settings->setHomeAssistant(parseBoolArg(request->arg("homeAssistant")));
            if (request->hasArg("haUser"))
                settings->setHomeAssistantUser(request->arg("haUser"));
            if (request->hasArg("haPassword"))
                settings->setHomeAssistantPassword(request->arg("haPassword"));
            if (request->hasArg("haIP"))
                settings->setHomeAssistantIP(request->arg("haIP"));
            if (request->hasArg("haPort"))
                settings->setHomeAssistantPort(request->arg("haPort").toInt());
            if (request->hasArg("haTopic"))
                settings->setHomeAssistantTopic(request->arg("haTopic"));
            if (request->hasArg("momentaryButtons"))
                settings->setMomentaryButtons(parseBoolArg(request->arg("momentaryButtons")));
#ifdef GM_GROUP_WARMUP
            if (request->hasArg("groupWarmup"))
                settings->setGroupWarmup(parseBoolArg(request->arg("groupWarmup")));
#endif
#ifdef GM_DRINKS
            if (request->hasArg("tankSize") && request->arg("tankSize").toInt() > 0) // an emptied field keeps the size
                settings->setTankMl(descale_plan::clampTank(request->arg("tankSize").toInt()));
#endif
            if (request->hasArg("flushDuration"))
                settings->setFlushDuration(request->arg("flushDuration").toInt());
            if (request->hasArg("warnWaterLevel"))
                settings->setWarnWaterLevel(request->arg("warnWaterLevel").toInt());
            if (request->hasArg("warnFlush"))
                settings->setWarnFlush(request->arg("warnFlush").toInt());
            if (request->hasArg("warnSteamSwitch"))
                settings->setWarnSteamSwitch(request->arg("warnSteamSwitch").toInt());
            if (request->hasArg("warnScaleConnected"))
                settings->setWarnScaleConnected(request->arg("warnScaleConnected").toInt());
            if (request->hasArg("warnScaleBattery"))
                settings->setWarnScaleBattery(request->arg("warnScaleBattery").toInt());
            if (request->hasArg("warnTemperature"))
                settings->setWarnTemperature(request->arg("warnTemperature").toInt());
            if (request->hasArg("warnBackflush"))
                settings->setWarnBackflush(request->arg("warnBackflush").toInt());
            if (request->hasArg("warnDescaling"))
                settings->setWarnDescaling(request->arg("warnDescaling").toInt());
            if (request->hasArg("backflushIntervalDays"))
                settings->setBackflushIntervalDays(request->arg("backflushIntervalDays").toInt());
            if (request->hasArg("backflushIntervalShots"))
                settings->setBackflushIntervalShots(request->arg("backflushIntervalShots").toInt());
            if (request->hasArg("descalingIntervalWeeks"))
                settings->setDescalingIntervalWeeks(request->arg("descalingIntervalWeeks").toInt());
            if (request->hasArg("descalingIntervalShots"))
                settings->setDescalingIntervalShots(request->arg("descalingIntervalShots").toInt());
            if (request->hasArg("delayAdjust"))
                settings->setDelayAdjust(parseBoolArg(request->arg("delayAdjust")));
            if (request->hasArg("brewDelay"))
                settings->setBrewDelay(request->arg("brewDelay").toDouble());
            if (request->hasArg("grindDelay"))
                settings->setGrindDelay(request->arg("grindDelay").toDouble());
            if (request->hasArg("timezone"))
                settings->setTimezone(request->arg("timezone"));
            if (request->hasArg("clock24hFormat"))
                settings->setClockFormat(parseBoolArg(request->arg("clock24hFormat")));
            if (request->hasArg("standbyTimeout"))
                settings->setStandbyTimeout(request->arg("standbyTimeout").toInt() * 1000);
            if (request->hasArg("mainBrightness"))
                settings->setMainBrightness(request->arg("mainBrightness").toInt());
            if (request->hasArg("standbyBrightness"))
                settings->setStandbyBrightness(request->arg("standbyBrightness").toInt());
            if (request->hasArg("standbyBrightnessTimeout"))
                settings->setStandbyBrightnessTimeout(request->arg("standbyBrightnessTimeout").toInt() * 1000);
            if (request->hasArg("steamPumpPercentage"))
                settings->setSteamPumpPercentage(request->arg("steamPumpPercentage").toFloat());
            if (request->hasArg("steamPumpCutoff"))
                settings->setSteamPumpCutoff(request->arg("steamPumpCutoff").toFloat());
            if (request->hasArg("themeMode"))
                settings->setThemeMode(request->arg("themeMode").toInt());
            if (request->hasArg("statusDisplayMode"))
                settings->setStatusDisplayMode(request->arg("statusDisplayMode").toInt());
            if (request->hasArg("albaRefillInterlock"))
                settings->setAlbaRefillInterlock(request->arg("albaRefillInterlock") == "1");
            if (request->hasArg("sunriseIdle"))
                settings->setSunriseIdle(request->arg("sunriseIdle"));
            if (request->hasArg("sunriseActive"))
                settings->setSunriseActive(request->arg("sunriseActive"));
            if (request->hasArg("sunriseFinished"))
                settings->setSunriseFinished(request->arg("sunriseFinished"));
            if (request->hasArg("sunriseError"))
                settings->setSunriseError(request->arg("sunriseError"));
            if (request->hasArg("sunriseExtBrightness"))
                settings->setSunriseExtBrightness(request->arg("sunriseExtBrightness").toInt());
            if (request->hasArg("emptyTankDistance"))
                settings->setEmptyTankDistance(request->arg("emptyTankDistance").toInt());
            if (request->hasArg("fullTankDistance"))
                settings->setFullTankDistance(request->arg("fullTankDistance").toInt());
            if (request->hasArg("altRelayFunction"))
                settings->setAltRelayFunction(request->arg("altRelayFunction").toInt());
            if (request->hasArg("buttonBehavior"))
                settings->setButtonBehaviorList(explode(request->arg("buttonBehavior"), ','));
            if (request->hasArg("commutationGain"))
                settings->setCommutationGain(request->arg("commutationGain").toFloat());
            if (request->hasArg("convergenceGain"))
                settings->setConvergenceGain(request->arg("convergenceGain").toFloat());
            if (request->hasArg("integralGain"))
                settings->setIntegralGain(request->arg("integralGain").toFloat());
            if (request->hasArg("maxPumpPower"))
                settings->setMaxPumpPower(request->arg("maxPumpPower").toFloat());
            if (request->hasArg("minPumpPower"))
                settings->setMinPumpPower(request->arg("minPumpPower").toFloat());
            if (request->hasArg("savedScale"))
                settings->setSavedScale(request->arg("savedScale"));
            if (request->hasArg("savedScaleName"))
                settings->setSavedScaleName(request->arg("savedScaleName"));
            if (request->hasArg("autowakeupEnabled"))
                settings->setAutoWakeupEnabled(parseBoolArg(request->arg("autowakeupEnabled")));
            if (request->hasArg("autowakeupSchedules")) {
                std::vector<AutoWakeupSchedule> schedules = parseAutoWakeupSchedules(request->arg("autowakeupSchedules"));
                if (schedules.empty()) {
                    schedules.push_back(AutoWakeupSchedule("07:00")); // Default fallback
                }
                settings->setAutoWakeupSchedules(schedules);
            }
            saved = settings->save(true);
        });
        if (!saved) {
            JsonDocument failure;
            failure["error"] = (profileError.isEmpty() ? controller->getSettings().getSaveError() : profileError) +
                               ". Restart cancelled; retry saving.";
            String body;
            serializeJson(failure, body);
            request->send(500, "application/json", body);
            return;
        }
        pluginManager->trigger("settings:changed");
        controller->setTargetTemp(controller->getTargetTemp());
        controller->setPressureScale();
        controller->setMachineHardware();
        controller->setScaleFactors();
        controller->setHeaterSettings();
        controller->setPumpModelCoeffs();
    }

    JsonDocument doc(&psramAllocator);
    Settings const &settings = controller->getSettings();
    doc["controllerError"] = controller->getError();
    doc["machineHardwareConfiguration"] = hardwareSupported;
    doc["machineHardwareReady"] = controller->isMachineHardwareReady();
    if (request->method() == HTTP_POST)
        doc["machineHardwareApplyPending"] =
            previousHardwareHash != machineHardwareHash(settings.getMachineHardware()) && !controller->isMachineHardwareReady();
    doc["machineHardwareError"] = controller->isMachineHardwareError();
    doc["steamControlsAvailable"] = controller->isSteamControlsAvailable();
    if (hardwareSupported) {
        doc["defaultSteamMode"] = settings.getDefaultSteamMode();
        doc["systemLedFunction"] = settings.getSystemLedFunction();
        doc["baristaLedFunction"] = settings.getBaristaLedFunction();
        doc["systemLedBrightness"] = settings.getSystemLedBrightness();
        doc["systemLedMinBrightness"] = settings.getSystemLedMinBrightness();
        doc["systemLedCycleTimeMs"] = settings.getSystemLedCycleTimeMs();
        doc["baristaLedBrightness"] = settings.getBaristaLedBrightness();
        doc["baristaLedMinBrightness"] = settings.getBaristaLedMinBrightness();
        doc["baristaLedCycleTimeMs"] = settings.getBaristaLedCycleTimeMs();
        doc["steamRefillMode"] = settings.getSteamRefillMode();
        doc["steamRefillPostClearSeconds"] = settings.getSteamRefillPostClearSeconds();
        writeMachineHardware(doc.as<JsonObject>(), settings.getMachineHardware());
    }
    doc["startupMode"] = settings.getStartupMode() == MODE_BREW ? "brew" : "standby";
    doc["startupProfile"] = settings.getStartupProfile();
    doc["targetSteamTemp"] = settings.getTargetSteamTemp();
    doc["targetWaterTemp"] = settings.getTargetWaterTemp();
    if (!addMachineProfileSettings(doc, settings, controller->getSystemInfo(), hardwareSupported)) {
        request->send(500, "application/json", "{\"error\":\"Could not read machine profile settings\"}");
        return;
    }
    doc["setupDone"] = settings.isSetupDone();
    doc["setupStep"] = settings.getSetupStep();
    doc["homekit"] = settings.isHomekit();
    doc["homeAssistant"] = settings.isHomeAssistant();
    doc["haUser"] = settings.getHomeAssistantUser();
    doc["haPassword"] = settings.getHomeAssistantPassword();
    doc["haIP"] = settings.getHomeAssistantIP();
    doc["haPort"] = settings.getHomeAssistantPort();
    doc["haTopic"] = settings.getHomeAssistantTopic();
    doc["heaterCoordinationEnabled"] = settings.isHeaterCoordinationEnabled();
    doc["heaterHandoverMs"] = settings.getHeaterHandoverMs();
    doc["pid"] = settings.getPid();
    doc["boilerStep"] = settings.getBoilerStepResponse(); // so that a settings file carries it with the gains
    doc["steamPid"] = settings.getSteamPid();
    doc["pumpModelCoeffs"] = settings.getPumpModelCoeffs();
    doc["pumpSlipCoeffs"] = settings.getPumpSlipCoeffs();
    doc["wifiSsid"] = settings.getWifiSsid();
    doc["wifiPassword"] = apMode ? "---unchanged---" : settings.getWifiPassword();
    doc["apPassword"] = settings.getWifiApPassword();
    doc["mdnsName"] = settings.getMdnsName();
    doc["temperatureOffset"] = String(settings.getTemperatureOffset());
    doc["pressureOffset"] = String(settings.getPressureOffset());
    doc["pressureScaling"] = String(settings.getPressureScaling());
    doc["scaleFactor1"] = settings.getScaleFactor1();
    doc["scaleFactor2"] = settings.getScaleFactor2();
    doc["hardwareScaleSampleRateSps"] = settings.getHardwareScaleSampleRateSps();
    doc["hardwareScaleIdleAlpha"] = settings.getHardwareScaleIdleAlpha();
    doc["hardwareScaleActiveAlpha"] = settings.getHardwareScaleActiveAlpha();
    doc["preferredScaleSource"] = settings.getPreferredScaleSource();
    doc["boilerFillActive"] = settings.isBoilerFillActive();
    doc["startupFillTime"] = settings.getStartupFillTime() / 1000;
    doc["steamFillTime"] = settings.getSteamFillTime() / 1000;
    doc["smartDoseActive"] = settings.isSmartDoseActive();
    doc["smartDoseAutomagic"] = settings.isSmartDoseAutomagic();
    doc["dosingCupEnabled"] = settings.isDosingCupEnabled();
    doc["portafilterEnabled"] = settings.isPortafilterEnabled();
    doc["portafilterScale"] = settings.getPortafilterScale();
    doc["portafilterWeight"] = settings.getPortafilterWeight();
    doc["smartDoseMode"] = settings.getSmartDoseMode();
    doc["smartDoseScale"] = settings.getSmartDoseScale();
    doc["manualDoseScale"] = settings.getManualDoseScale();
    doc["dosingCupWeight"] = settings.getDosingCupWeight();
    doc["smartGrindActive"] = settings.isSmartGrindActive();
    doc["smartGrindIp"] = settings.getSmartGrindIp();
    doc["smartGrindMode"] = settings.getSmartGrindMode();
    doc["mahlkonigActive"] = settings.isMahlkonigActive();
    doc["mahlkonigRecipeProfiles"] = settings.getMahlkonigRecipeProfiles();
    doc["apMode"] = apMode; // read-only, the setup wizard offers Wi-Fi setup in AP mode
    doc["deviceIp"] = apMode ? WIFI_AP_IP.toString() : WiFi.localIP().toString(); // read-only, for plugin setup hints
    doc["momentaryButtons"] = settings.isMomentaryButtons();
#ifdef GM_GROUP_WARMUP
    doc["groupWarmup"] = settings.isGroupWarmup(); // absent on a firmware without it, so the web UI hides the toggle
#endif
#ifdef GM_DRINKS
    doc["tankSize"] = settings.getTankMl(); // absent without the drinks UI, so the web UI hides it
#endif
    doc["flushDuration"] = settings.getFlushDuration();
    doc["warnWaterLevel"] = settings.getWarnWaterLevel();
    doc["warnFlush"] = settings.getWarnFlush();
    doc["warnSteamSwitch"] = settings.getWarnSteamSwitch();
    doc["warnScaleConnected"] = settings.getWarnScaleConnected();
    doc["warnScaleBattery"] = settings.getWarnScaleBattery();
    doc["warnTemperature"] = settings.getWarnTemperature();
    doc["warnBackflush"] = settings.getWarnBackflush();
    doc["warnDescaling"] = settings.getWarnDescaling();
    doc["backflushIntervalDays"] = settings.getBackflushIntervalDays();
    doc["backflushIntervalShots"] = settings.getBackflushIntervalShots();
    doc["descalingIntervalWeeks"] = settings.getDescalingIntervalWeeks();
    doc["descalingIntervalShots"] = settings.getDescalingIntervalShots();
    doc["lastBackflushTime"] = settings.getLastBackflushTime();
    doc["lastDescalingTime"] = settings.getLastDescalingTime();
    doc["shotsSinceBackflush"] = settings.getShotsSinceBackflush();
    doc["shotsSinceDescaling"] = settings.getShotsSinceDescaling();
    doc["brewDelay"] = settings.getBrewDelay();
    doc["grindDelay"] = settings.getGrindDelay();
    doc["delayAdjust"] = settings.isDelayAdjust();
    doc["timezone"] = settings.getTimezone();
    doc["clock24hFormat"] = settings.isClock24hFormat();
    doc["standbyTimeout"] = settings.getStandbyTimeout() / 1000;
    doc["mainBrightness"] = settings.getMainBrightness();
    doc["standbyBrightness"] = settings.getStandbyBrightness();
    doc["standbyBrightnessTimeout"] = settings.getStandbyBrightnessTimeout() / 1000;
    doc["steamPumpPercentage"] = settings.getSteamPumpPercentage();
    doc["steamPumpCutoff"] = settings.getSteamPumpCutoff();
    doc["themeMode"] = settings.getThemeMode();
    doc["statusDisplayMode"] = settings.getStatusDisplayMode();
    doc["albaRefillInterlock"] = settings.getAlbaRefillInterlock();
    doc["sunriseIdle"] = settings.getSunriseIdle();
    doc["sunriseActive"] = settings.getSunriseActive();
    doc["sunriseFinished"] = settings.getSunriseFinished();
    doc["sunriseError"] = settings.getSunriseError();
    doc["sunriseExtBrightness"] = settings.getSunriseExtBrightness();
    doc["emptyTankDistance"] = settings.getEmptyTankDistance();
    doc["fullTankDistance"] = settings.getFullTankDistance();
    doc["altRelayFunction"] = settings.getAltRelayFunction();
    // Add auto-wakeup settings to response
    doc["autowakeupEnabled"] = settings.isAutoWakeupEnabled();
    doc["buttonBehavior"] = implode(settings.getButtonBehaviorList(), ",");
    doc["commutationGain"] = settings.getCommutationGain();
    doc["convergenceGain"] = settings.getConvergenceGain();
    doc["integralGain"] = settings.getIntegralGain();
    doc["maxPumpPower"] = settings.getMaxPumpPower();
    doc["minPumpPower"] = settings.getMinPumpPower();
    doc["savedScale"] = settings.getSavedScale();
    doc["savedScaleName"] = settings.getSavedScaleName();

    // Add schedule format with days
    doc["autowakeupSchedules"] = serializeAutoWakeupSchedules(settings.getAutoWakeupSchedules());
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    serializeJson(doc, *response);
    request->send(response);

    // The server sends the reply only after this handler returns, so loop() restarts, once the reply has had time to go out.
    if (request->method() == HTTP_POST && request->hasArg("restart")) {
        restartRequestedAt = millis();
        restartRequested = true;
    }
}

void WebUIPlugin::handleBLEScaleList(AsyncWebServerRequest *request) {
    JsonDocument doc(&psramAllocator);
    JsonArray scalesArray = doc.to<JsonArray>();
    std::vector<DiscoveredDevice> devices = BLEScales.getDiscoveredScales();
    for (const DiscoveredDevice &device : BLEScales.getDiscoveredScales()) {
        JsonDocument scale(&psramAllocator);
        scale["uuid"] = device.getAddress().toString();
        scale["name"] = device.getName();
        scale["rssi"] = device.getRSSI();
        scalesArray.add(scale);
    }
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    serializeJson(doc, *response);
    request->send(response);
}

void WebUIPlugin::handleBLEScaleScan(AsyncWebServerRequest *request) {
    if (request->method() != HTTP_POST) {
        request->send(404);
        return;
    }
    BLEScales.scan();
    JsonDocument doc(&psramAllocator);
    doc["success"] = true;
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    serializeJson(doc, *response);
    request->send(response);
}

void WebUIPlugin::handleBLEScaleConnect(AsyncWebServerRequest *request) {
    if (request->method() != HTTP_POST) {
        request->send(404);
        return;
    }
    BLEScales.connect(request->arg("uuid").c_str());
    JsonDocument doc(&psramAllocator);
    doc["success"] = true;
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    serializeJson(doc, *response);
    request->send(response);
}

void WebUIPlugin::handleBLEScaleForget(AsyncWebServerRequest *request) {
    if (request->method() != HTTP_POST) {
        request->send(404);
        return;
    }
    BLEScales.forget();
    JsonDocument doc(&psramAllocator);
    doc["success"] = true;
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    serializeJson(doc, *response);
    request->send(response);
}

void WebUIPlugin::handleBLEScaleInfo(AsyncWebServerRequest *request) {
    JsonDocument doc(&psramAllocator);
    doc["connected"] = BLEScales.isConnected();
    doc["name"] = BLEScales.getName();
    doc["uuid"] = BLEScales.getUUID();
    doc["rssi"] = BLEScales.getRSSI();
    doc["saved"] = controller->getSettings().getSavedScale();
    doc["savedName"] = controller->getSettings().getSavedScaleName();
    doc["hasBattery"] = BLEScales.hasBatteryLevel();
    // Only surface the numeric when the scale reports one — a 255 sentinel
    // (REMOTE_SCALES_BATTERY_UNKNOWN) would otherwise render as a fake "255%".
    if (BLEScales.hasBatteryLevel()) {
        const uint8_t pct = BLEScales.getBatteryLevel();
        if (pct != REMOTE_SCALES_BATTERY_UNKNOWN) {
            doc["battery"] = pct;
        }
    }
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    serializeJson(doc, *response);
    request->send(response);
}

void WebUIPlugin::updateOTAStatus(const String &version) {
    if (!wsHandler.hasClients())
        return;
    refreshStorage();
    sendOTAStatus();
}

void WebUIPlugin::startUpdateCheck() {
    checkRequested = false;
    checkUrl = ota->getReleaseUrl();
    foundRelease = {};
    checkState = CheckState::Running;
    // On core 1, as in refreshStorage(). The stack is as large as the main loop's, which ran the TLS handshake before.
    const BaseType_t created = xTaskCreatePinnedToCore(
        [](void *param) {
            static_cast<WebUIPlugin *>(param)->findLatestRelease();
            vTaskDelete(NULL);
        },
        "UpdateCheck", UPDATE_CHECK_STACK_SIZE, this, 1, NULL, 1);
    if (created != pdPASS) {
        ESP_LOGW("WebUIPlugin", "No task to check for updates");
        checkState = CheckState::Done; // a check that found nothing
    }
}

// Runs in the task. Until it sets Done, checkUrl and foundRelease are the task's; after that they are loop()'s.
void WebUIPlugin::findLatestRelease() {
    const unsigned long started = millis();
    foundRelease = ota->findLatestRelease(checkUrl);
    ESP_LOGI("WebUIPlugin", "Checked for updates in %lu ms, %u bytes of stack left", millis() - started,
             static_cast<unsigned>(uxTaskGetStackHighWaterMark(NULL)));
    checkState = CheckState::Done;
}

void WebUIPlugin::finishUpdateCheck() {
    checkState = CheckState::Idle;
    if (checkRequested) {
        return; // the channel changed meanwhile: this release is the old channel's, and loop() checks again
    }
    ota->setLatestRelease(foundRelease);
    pluginManager->trigger("ota:update:status", "value", ota->isUpdateAvailable() || ota->isUpdateAvailable(true));
#ifdef GM_OTA_CHECK_RETRY
    updateCheck.checked(millis(), !ota->getCurrentVersion().isEmpty());
    if (ota->getCurrentVersion().isEmpty()) {
        ESP_LOGW("WebUIPlugin", "Update check found no release; next try in %lu s",
                 static_cast<unsigned long>(updateCheck.waitMs() / 1000));
    }
#else
    lastUpdateCheck = millis();
#endif
    updateOTAStatus(ota->getCurrentVersion());
}

void WebUIPlugin::refreshStorage() {
    if (storageReading.exchange(true))
        return;
    // On core 1: the task watchdog and IdleTurn.h need core 0's idle task to run.
    const BaseType_t created = xTaskCreatePinnedToCore(
        [](void *param) {
            static_cast<WebUIPlugin *>(param)->readStorage();
            vTaskDelete(NULL);
        },
        "StorageFigures", configMINIMAL_STACK_SIZE * 6, this, 1, NULL, 1);
    if (created != pdPASS) {
        ESP_LOGW("WebUIPlugin", "No task to read the storage figures");
        storageReading = false;
    }
}

void WebUIPlugin::readStorage() {
    const unsigned long started = millis();
    StorageFigures now;
    {
        // The size of the partition never changes, and asking for it walks the file system too.
        std::lock_guard<std::mutex> lock(storageMutex);
        now.flashTotal = storage.flashTotal;
    }
    if (now.flashTotal == 0)
        now.flashTotal = LittleFS.totalBytes();
    now.flashUsed = LittleFS.usedBytes();
    if (controller->isSDCard()) {
        now.sdTotal = SD_MMC.cardSize();
        now.sdUsed = SD_MMC.usedBytes();
    }
    bool changed;
    {
        std::lock_guard<std::mutex> lock(storageMutex);
        changed = now.flashTotal != storage.flashTotal || now.flashUsed != storage.flashUsed || now.sdTotal != storage.sdTotal ||
                  now.sdUsed != storage.sdUsed;
        storage = now;
    }
    ESP_LOGI("WebUIPlugin", "Read the storage figures in %lu ms", millis() - started);
    storageReading = false;
    if (changed)
        storageChanged = true; // loop() sends them
}

void WebUIPlugin::sendOTAStatus() {
    if (!wsHandler.hasClients())
        return;
    Settings const &settings = controller->getSettings();
    JsonDocument doc(&psramAllocator);
    doc["latestVersion"] = ota->getCurrentVersion();
    doc["tp"] = "res:ota-settings";
    doc["displayUpdateAvailable"] = ota->isUpdateAvailable(false);
    doc["controllerUpdateAvailable"] = ota->isUpdateAvailable(true);
    doc["displayVersion"] = BUILD_GIT_VERSION;
    doc["controllerVersion"] = controller->getSystemInfo().version;
    doc["hardware"] = controller->getSystemInfo().hardware;
    doc["displayUptime"] = static_cast<uint32_t>(esp_timer_get_time() / 1000000LL);
    doc["displayResetReason"] = static_cast<int>(esp_reset_reason());
    doc["displayIPAddress"] = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "";
    doc["displayAPAddress"] = apMode ? WiFi.softAPIP().toString() : "";
    doc["latestVersion"] = ota->getCurrentVersion();
    doc["channel"] = settings.getOTAChannel();
    doc["updating"] = updating;
#ifdef GM_OTA_INSTALL_TAG
    doc["updating"] = updating || tagRequested;
    doc["installTag"] = true; // req:ota-start takes a "tag" (fork/scripts/bench/gm.py update)
#endif
    StorageFigures figures;
    {
        std::lock_guard<std::mutex> lock(storageMutex);
        figures = storage;
    }
    if (figures.flashTotal > 0) {
        const size_t total = figures.flashTotal;
        const size_t used = figures.flashUsed;
        doc["spiffsTotal"] = static_cast<uint32_t>(total);
        doc["spiffsUsed"] = static_cast<uint32_t>(used);
        doc["spiffsFree"] = static_cast<uint32_t>(total > used ? total - used : 0);
        doc["spiffsUsedPct"] = static_cast<uint8_t>((static_cast<uint64_t>(used) * 100) / total);
    }
    // Memory usage metrics
    {
        size_t free = heap_caps_get_free_size(MALLOC_CAP_DEFAULT | MALLOC_CAP_INTERNAL);
        size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT | MALLOC_CAP_INTERNAL);
        size_t total = heap_caps_get_total_size(MALLOC_CAP_DEFAULT | MALLOC_CAP_INTERNAL);
        doc["heapFree"] = static_cast<uint32_t>(free);
        doc["heapLargest"] = static_cast<uint32_t>(largest);
        doc["heapTotal"] = static_cast<uint32_t>(total);
    }
    doc["controllerTaskHealth"] = controller->isTaskHealthy();
#ifndef GAGGIMATE_HEADLESS
    doc["uiTaskHealth"] = controller->getUI()->isTaskHealthy();
#endif
    if (figures.sdTotal > 0) {
        const uint64_t total = figures.sdTotal;
        const uint64_t used = figures.sdUsed;
        doc["sdTotal"] = total;
        doc["sdUsed"] = used;
        doc["sdFree"] = total > used ? total - used : 0;
        // Provide integer percentage to avoid float JSON
        doc["sdUsedPct"] = static_cast<uint8_t>((used * 100) / total);
    }
    wsHandler.broadcastJson(doc);
}

void WebUIPlugin::updateOTAProgress(uint8_t phase, int progress) {
    if (!wsHandler.hasClients())
        return;
    JsonDocument doc(&psramAllocator);
    doc["tp"] = "evt:ota-progress";
    doc["phase"] = phase;
    doc["progress"] = progress;
    wsHandler.broadcastJson(doc);
}

static String profileImageTempPath(const String &id) { return String(profile_image::DIR) + "/" + id + ".tmp"; }

void WebUIPlugin::handleProfileImageBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (request->method() != HTTP_POST)
        return;
    const String id = request->arg("id");
    if (index == 0) {
        if (imageUploadFile)
            imageUploadFile.close();
        imageUploadRequest = request;
        imageUploadError = "";
        if (!controller->isSDCard())
            imageUploadError = "No SD card";
        else if (controller->isUpdating())
            imageUploadError = "Update in progress";
        else if (!profile_image::isValidId(id) || !profileManager->profileExists(id))
            imageUploadError = "Unknown profile";
        else if (total != profile_image::FILE_BYTES || len < profile_image::HEADER_BYTES)
            imageUploadError = "Image must be 300x300";
        else {
            uint32_t header = 0;
            memcpy(&header, data, sizeof(header));
            if (header != profile_image::HEADER)
                imageUploadError = "Invalid image header";
        }
        if (imageUploadError.isEmpty()) {
            SD_MMC.mkdir(profile_image::DIR);
            imageUploadFile = SD_MMC.open(profileImageTempPath(id), FILE_WRITE);
            if (!imageUploadFile)
                imageUploadError = "Could not write to SD card";
        }
    }
    if (request != imageUploadRequest || !imageUploadError.isEmpty() || !imageUploadFile)
        return;
    if (imageUploadFile.write(data, len) != len) {
        imageUploadError = "Could not write to SD card";
        imageUploadFile.close();
        SD_MMC.remove(profileImageTempPath(id));
        return;
    }
    if (index + len == total) {
        imageUploadFile.close();
        SD_MMC.remove(profile_image::path(id));
        if (!SD_MMC.rename(profileImageTempPath(id).c_str(), profile_image::path(id).c_str()))
            imageUploadError = "Could not write to SD card";
    }
}

void WebUIPlugin::handleProfileImage(AsyncWebServerRequest *request) {
    const String id = request->arg("id");
    if (!controller->isSDCard()) {
        request->send(404, "text/plain", "No SD card");
        return;
    }
    if (controller->isUpdating()) {
        request->send(503, "text/plain", "Update in progress");
        return;
    }
    if (!profile_image::isValidId(id)) {
        request->send(400, "text/plain", "Invalid profile id");
        return;
    }
    switch (request->method()) {
    case HTTP_GET:
        if (SD_MMC.exists(profile_image::path(id)))
            request->send(SD_MMC, profile_image::path(id), "application/octet-stream");
        else
            request->send(404, "text/plain", "No image");
        return;
    case HTTP_DELETE:
        SD_MMC.remove(profile_image::path(id));
        pluginManager->trigger("profiles:image:change", "id", id);
        request->send(200, "application/json", "{}");
        return;
    case HTTP_POST: {
        if (request != imageUploadRequest) {
            request->send(400, "text/plain", "Image must be 300x300");
            return;
        }
        imageUploadRequest = nullptr;
        if (imageUploadFile) {
            imageUploadFile.close(); // body ended short of Content-Length
            imageUploadError = "Incomplete upload";
        }
        if (!imageUploadError.isEmpty()) {
            request->send(400, "text/plain", imageUploadError);
            return;
        }
        pluginManager->trigger("profiles:image:change", "id", id);
        request->send(200, "application/json", "{}");
        return;
    }
    default:
        request->send(405);
    }
}

void WebUIPlugin::handleCoreDumpDownload(AsyncWebServerRequest *request) {
    // Check if core dump is available
    size_t coreAddr, coreSize;
    if (esp_core_dump_image_get(&coreAddr, &coreSize) != ESP_OK || coreSize == 0) {
        request->send(404, "text/plain", "No core dump available");
        return;
    }

    // Find the coredump partition
    const esp_partition_t *coredump_partition =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (coredump_partition == nullptr) {
        request->send(500, "text/plain", "Core dump partition not found");
        return;
    }

    ESP_LOGI("WebUIPlugin", "Streaming core dump: %d bytes from 0x%x", coreSize, coreAddr);

    // Create a streaming response
    AsyncWebServerResponse *response =
        request->beginResponse("application/octet-stream", coreSize,
                               [coredump_partition, coreSize](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
                                   // Calculate how much to read
                                   size_t remaining = coreSize - index;
                                   size_t toRead = (remaining < maxLen) ? remaining : maxLen;

                                   if (toRead == 0)
                                       return 0;

                                   // Read from partition
                                   esp_err_t err = esp_partition_read(coredump_partition, index, buffer, toRead);
                                   if (err != ESP_OK) {
                                       ESP_LOGE("WebUIPlugin", "Failed to read core dump: %s", esp_err_to_name(err));
                                       return 0;
                                   }

                                   return toRead;
                               });

    // Set appropriate headers
    response->addHeader("Content-Disposition", "attachment; filename=\"coredump.bin\"");
    response->addHeader("Cache-Control", "no-cache");

    request->send(response);
}
