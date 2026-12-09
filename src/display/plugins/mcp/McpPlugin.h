#pragma once

#include "McpTools.h"
#include <display/core/Plugin.h>

class AsyncWebServer;
class AsyncWebServerRequest;

class McpPlugin : public Plugin, public gm::mcp::ToolDataSource {
  public:
    McpPlugin() : catalog(*this) {}

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override {}

    struct RequestState;

  private:
    class WebHandler;

    void registerRoutes(AsyncWebServer *server);
    void beginRequest(AsyncWebServerRequest *request);
    void receiveBody(AsyncWebServerRequest *request, uint8_t *data, size_t length, size_t index, size_t total);
    void processRequest(AsyncWebServerRequest *request, RequestState &state);
    bool originAllowed(const char *origin) const;

    bool storageBusy() const override;
    void writeMachineStatus(JsonObject output) override;
    bool readProfiles(std::vector<gm::mcp::ProfileSummary> &profiles, std::string &error) override;
    bool readProfile(const char *id, JsonObject output, std::string &error) override;
    size_t readRecentShots(ShotIndexEntry *entries, size_t maximum) override;

    Controller *controller = nullptr;
    gm::mcp::ToolCatalog catalog;
};
