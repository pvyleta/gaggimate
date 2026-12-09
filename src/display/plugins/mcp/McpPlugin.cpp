#ifdef GM_MCP_SERVER

#include "McpPlugin.h"

#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <display/core/Controller.h>
#include <display/core/ProfileManager.h>
#include <display/core/constants.h>
#include <display/models/profile.h>
#include <display/plugins/ShotHistoryPlugin.h>
#include <display/util/PsramAllocator.h>
#include <memory>
#include <new>
#include <version.h>

using namespace gm::mcp;

namespace gm::mcp {
inline constexpr size_t MAX_REQUEST_BYTES = 16 * 1024;
inline constexpr size_t MAX_RESPONSE_BYTES = 64 * 1024;
} // namespace gm::mcp

struct McpPlugin::RequestState {
    gm::mcp::Text body;
    bool requestSeen = false;
    bool complete = false;
    bool responded = false;
    bool tooLarge = false;
    bool invalidChunk = false;
};

namespace {

using gm::mcp::MAX_REQUEST_BYTES;
using gm::mcp::MAX_RESPONSE_BYTES;
using gm::mcp::Text;
using RequestState = McpPlugin::RequestState;

struct TextWriter {
    Text &text;
    size_t write(uint8_t value) {
        text.push_back(static_cast<char>(value));
        return 1;
    }
    size_t write(const uint8_t *data, size_t size) {
        text.append(reinterpret_cast<const char *>(data), size);
        return size;
    }
};

const char *headerValue(AsyncWebServerRequest *request, const char *name) {
    const AsyncWebHeader *header = request->getHeader(name);
    return header == nullptr ? nullptr : header->value().c_str();
}

String headerCopy(AsyncWebServerRequest *request, const char *name) {
    const char *value = headerValue(request, name);
    return value == nullptr ? String() : String(value);
}

void deleteState(AsyncWebServerRequest *request);

RequestState *stateFor(AsyncWebServerRequest *request, bool create) {
    if (request->_tempObject != nullptr)
        return static_cast<McpPlugin::RequestState *>(request->_tempObject);
    if (!create)
        return nullptr;
    auto *state = new (std::nothrow) McpPlugin::RequestState();
    if (state == nullptr)
        return nullptr;
    request->_tempObject = state;
    request->onDisconnect([request] { deleteState(request); });
    return state;
}

void deleteState(AsyncWebServerRequest *request) {
    auto *state = static_cast<McpPlugin::RequestState *>(request->_tempObject);
    request->_tempObject = nullptr;
    delete state;
}

void sendSimple(AsyncWebServerRequest *request, McpPlugin::RequestState *state, int code, const char *message,
                bool allowPost = false) {
    if (state != nullptr) {
        if (state->responded)
            return;
        state->responded = true;
    }
    const size_t length = std::strlen(message);
    auto *response =
        request->beginResponse("application/json", length, [message, length](uint8_t *buffer, size_t maximum, size_t index) {
            if (index >= length)
                return static_cast<size_t>(0);
            const size_t count = std::min(maximum, length - index);
            std::memcpy(buffer, message + index, count);
            return count;
        });
    response->setCode(code);
    response->addHeader("Cache-Control", "no-store");
    if (allowPost)
        response->addHeader("Allow", "POST");
    request->send(response);
}

const char *modeName(int mode) {
    switch (mode) {
    case MODE_STANDBY:
        return "standby";
    case MODE_BREW:
        return "brew";
    case MODE_STEAM:
        return "steam";
    case MODE_WATER:
        return "water";
    case MODE_GRIND:
        return "grind";
    default:
        return "unknown";
    }
}

} // namespace

#ifndef GAGGIMATE_SIM
// MCP clients must send "Accept: application/json, text/event-stream" (Streamable HTTP). ESPAsyncWebServer 3.12.0 marks
// any request whose Accept names text/event-stream as an SSE request (RCT_EVENT, WebRequest.cpp), and the handler that
// server->on() creates takes only plain HTTP requests (AsyncCallbackWebHandler::canHandle requires isHTTP()). Such a
// request would fall through to the web UI's catch-all and get index.html. This handler matches the URI the way
// server->on("/mcp") does (/mcp or /mcp/...), whatever the Accept header says, and leaves WebSocket upgrades alone.
class McpPlugin::WebHandler : public AsyncWebHandler {
  public:
    explicit WebHandler(McpPlugin &plugin) : plugin(plugin) {}

    bool canHandle(AsyncWebServerRequest *request) const override {
        return !request->isWebSocketUpgrade() && uri.matches(request);
    }
    void handleRequest(AsyncWebServerRequest *request) override { plugin.beginRequest(request); }
    void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t length, size_t index, size_t total) override {
        plugin.receiveBody(request, data, length, index, total);
    }
    bool isRequestHandlerTrivial() const override { return false; }

  private:
    McpPlugin &plugin;
    AsyncURIMatcher uri{"/mcp"};
};
#endif

void McpPlugin::setup(Controller *_controller, PluginManager *pluginManager) {
    controller = _controller;
    pluginManager->on("webui:server:register",
                      [this](Event const &event) { registerRoutes(event.getPointer<AsyncWebServer>("server")); });
}

void McpPlugin::registerRoutes(AsyncWebServer *server) {
    if (server == nullptr)
        return;
#ifdef GAGGIMATE_SIM
    // The simulator's web-server shim has no custom handlers and does not treat text/event-stream requests specially.
    server->on(
        "/mcp", HTTP_ANY, [this](AsyncWebServerRequest *request) { beginRequest(request); }, nullptr,
        [this](AsyncWebServerRequest *request, uint8_t *data, size_t length, size_t index, size_t total) {
            receiveBody(request, data, length, index, total);
        });
#else
    server->addHandler(new WebHandler(*this)); // the server owns its handlers
#endif
}

void McpPlugin::beginRequest(AsyncWebServerRequest *request) {
    RequestState *state = stateFor(request, request->method() == HTTP_POST);
    if (request->method() != HTTP_POST) {
        sendSimple(request, state, 405, TRANSPORT_METHOD_NOT_ALLOWED, true);
        return;
    }
    if (state == nullptr) {
        sendSimple(request, nullptr, 500, TRANSPORT_OUT_OF_MEMORY);
        return;
    }
    if (state->responded)
        return;
    if (!originAllowed(headerValue(request, "Origin"))) {
        sendSimple(request, state, 403, TRANSPORT_ORIGIN_NOT_ALLOWED);
        return;
    }
    if (!asciiEqual(request->contentType().c_str(), "application/json")) {
        sendSimple(request, state, 415, TRANSPORT_WRONG_CONTENT_TYPE);
        return;
    }
    if (request->contentLength() > MAX_REQUEST_BYTES) {
        sendSimple(request, state, 413, TRANSPORT_BODY_TOO_LARGE);
        return;
    }
    state->requestSeen = true;
    if (state->tooLarge) {
        sendSimple(request, state, 413, TRANSPORT_BODY_TOO_LARGE);
        return;
    }
    if (state->invalidChunk) {
        sendSimple(request, state, 400, TRANSPORT_INVALID_CHUNKS);
        return;
    }
    if (request->contentLength() == 0)
        state->complete = true;
    if (state->complete)
        processRequest(request, *state);
}

void McpPlugin::receiveBody(AsyncWebServerRequest *request, uint8_t *data, size_t length, size_t index, size_t total) {
    if (request->method() != HTTP_POST)
        return;
    RequestState *state = stateFor(request, true);
    if (state == nullptr || state->responded || state->tooLarge || state->invalidChunk)
        return;
    if (total > MAX_REQUEST_BYTES || index > MAX_REQUEST_BYTES || length > MAX_REQUEST_BYTES - index) {
        state->tooLarge = true;
        if (state->requestSeen)
            sendSimple(request, state, 413, TRANSPORT_BODY_TOO_LARGE);
        return;
    }
    if (index != state->body.size()) {
        state->invalidChunk = true;
        if (state->requestSeen)
            sendSimple(request, state, 400, TRANSPORT_INVALID_CHUNKS);
        return;
    }
    state->body.append(reinterpret_cast<const char *>(data), length);
    if (index + length == total) {
        state->complete = true;
        if (state->requestSeen)
            processRequest(request, *state);
    }
}

void McpPlugin::processRequest(AsyncWebServerRequest *httpRequest, RequestState &state) {
    if (state.responded)
        return;
    state.responded = true;

    JsonDocument request(&psramAllocator);
    JsonDocument response(&psramAllocator);
    Reply reply;
    const DeserializationError parseError = deserializeJson(request, state.body.data(), state.body.size());
    if (parseError) {
        writeParseError(response);
        reply.httpStatus = 400;
    } else {
        const String protocolHeader = headerCopy(httpRequest, "MCP-Protocol-Version");
        const String methodHeader = headerCopy(httpRequest, "Mcp-Method");
        const String nameHeader = headerCopy(httpRequest, "Mcp-Name");
        RequestHeaders headers{protocolHeader.c_str(), methodHeader.c_str(), nameHeader.c_str()};
        ServerHooks hooks;
        hooks.serverVersion = BUILD_GIT_VERSION;
        hooks.listTools = [this](JsonArray tools) { catalog.list(tools); };
        hooks.callTool = [this](const char *name, JsonObjectConst arguments, JsonDocument &output, std::string &error) {
            return catalog.call(name, arguments, output, error);
        };
        reply = handleRequest(request, headers, response, hooks);
    }

    if (measureJson(response) > MAX_RESPONSE_BYTES) {
        response.clear();
        response["jsonrpc"] = "2.0";
        if (validId(request["id"]))
            response["id"] = request["id"];
        writeError(response, -32603, "Response exceeds 64 KB");
        reply.httpStatus = 500;
    }

    auto text = std::shared_ptr<Text>(new (std::nothrow) Text());
    if (text == nullptr) {
        deleteState(httpRequest);
        httpRequest->send(500, "application/json", TRANSPORT_OUT_OF_MEMORY);
        return;
    }
    TextWriter writer{*text};
    serializeJson(response, writer);
    auto *httpResponse =
        httpRequest->beginResponse("application/json", text->size(), [text](uint8_t *buffer, size_t maximum, size_t index) {
            if (index >= text->size())
                return static_cast<size_t>(0);
            const size_t remaining = text->size() - index;
            const size_t count = std::min(maximum, remaining);
            std::memcpy(buffer, text->data() + index, count);
            return count;
        });
    httpResponse->setCode(reply.httpStatus);
    httpResponse->addHeader("Cache-Control", "no-store");
    httpRequest->send(httpResponse);
    deleteState(httpRequest);
}

bool McpPlugin::originAllowed(const char *origin) const {
    if (origin == nullptr)
        return true;
    String mdns = controller->getSettings().getMdnsName();
    if (originMatchesHost(origin, mdns.c_str()) || originMatchesHost(origin, (mdns + ".local").c_str()))
        return true;
    String localIp = WiFi.localIP().toString();
    String apIp = WiFi.softAPIP().toString();
    if (originMatchesHost(origin, localIp.c_str()) || originMatchesHost(origin, apIp.c_str()))
        return true;
#ifdef GAGGIMATE_SIM
    return originMatchesHost(origin, "localhost:8080") || originMatchesHost(origin, "127.0.0.1:8080");
#else
    return false;
#endif
}

bool McpPlugin::storageBusy() const { return controller->isUpdating(); }

void McpPlugin::writeMachineStatus(JsonObject output) {
    output["currentTemperatureC"] = controller->getCurrentTemp();
    output["targetTemperatureC"] = controller->getTargetTemp();
    output["currentPressureBar"] = controller->getCurrentPressure();
    output["targetPressureBar"] = controller->getTargetPressure();
    output["currentFlowMlS"] = controller->getCurrentPumpFlow();
    output["targetFlowMlS"] = controller->getTargetFlow();
    output["mode"] = controller->getMode();
    output["modeName"] = modeName(controller->getMode());
    output["active"] = controller->isActive();
    output["ready"] = controller->isReady();
    output["systemState"] = systemStateKey(controller->getSystemState());
    const String profileId = controller->getProfileManager()->getSelectedProfile().id;
    const String profileLabel = controller->getProfileManager()->getSelectedProfile().label;
    output["selectedProfile"]["id"] = profileId;
    output["selectedProfile"]["label"] = profileLabel;
}

bool McpPlugin::readProfiles(std::vector<ProfileSummary> &profiles, std::string &error) {
    (void)error;
    ProfileManager *manager = controller->getProfileManager();
    for (const String &id : manager->listProfiles()) {
        Profile profile;
        if (!manager->loadProfile(id, profile)) {
            error = "Failed to load a profile";
            return false;
        }
        profiles.push_back({id.c_str(), profile.label.c_str(), profile.utility});
    }
    return true;
}

bool McpPlugin::readProfile(const char *id, JsonObject output, std::string &error) {
    Profile profile;
    if (!controller->getProfileManager()->loadProfile(String(id), profile)) {
        error = "Profile not found or invalid";
        return false;
    }
    writeProfile(output, profile);
    return true;
}

size_t McpPlugin::readRecentShots(ShotIndexEntry *entries, size_t maximum) {
    return ShotHistory.readRecentEntries(entries, std::min(maximum, static_cast<size_t>(20)));
}

#endif
