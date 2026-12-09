#pragma once

#include "McpProtocol.h"
#include <algorithm>
#include <display/models/shot_log_format.h>
#include <initializer_list>
#include <memory>
#include <vector>

namespace gm::mcp {

struct ProfileSummary {
    std::string id;
    std::string label;
    bool utility = false;
};

class ToolDataSource {
  public:
    virtual ~ToolDataSource() = default;
    virtual bool storageBusy() const = 0;
    virtual void writeMachineStatus(JsonObject output) = 0;
    virtual bool readProfiles(std::vector<ProfileSummary> &profiles, std::string &error) = 0;
    virtual bool readProfile(const char *id, JsonObject output, std::string &error) = 0;
    virtual size_t readRecentShots(ShotIndexEntry *entries, size_t maximum) = 0;
};

inline JsonObject objectSchema(JsonObject parent, const char *key) {
    auto schema = parent[key].to<JsonObject>();
    schema["type"] = "object";
    return schema;
}

inline void stringProperty(JsonObject schema, const char *name, const char *description = nullptr) {
    auto property = schema["properties"][name].to<JsonObject>();
    property["type"] = "string";
    if (description != nullptr)
        property["description"] = description;
}

inline void numberProperty(JsonObject schema, const char *name) { schema["properties"][name]["type"] = "number"; }
inline void integerProperty(JsonObject schema, const char *name) { schema["properties"][name]["type"] = "integer"; }
inline void booleanProperty(JsonObject schema, const char *name) { schema["properties"][name]["type"] = "boolean"; }

inline void requiredFields(JsonObject schema, std::initializer_list<const char *> fields) {
    auto required = schema["required"].to<JsonArray>();
    for (const char *field : fields)
        required.add(field);
}

inline void emptyInputSchema(JsonObject tool) {
    auto schema = objectSchema(tool, "inputSchema");
    schema["additionalProperties"] = false;
}

inline void profileSummarySchema(JsonObject schema) {
    schema["type"] = "object";
    stringProperty(schema, "id");
    stringProperty(schema, "label");
    booleanProperty(schema, "utility");
    schema["additionalProperties"] = false;
    requiredFields(schema, {"id", "label", "utility"});
}

inline void profileSchema(JsonObject schema) {
    schema["type"] = "object";
    for (const char *name : {"id", "label", "type", "description"})
        stringProperty(schema, name);
    numberProperty(schema, "temperature");
    numberProperty(schema, "dose");
    for (const char *name : {"favorite", "selected", "utility"})
        booleanProperty(schema, name);

    auto phase = schema["properties"]["phases"].to<JsonObject>();
    phase["type"] = "array";
    auto phaseItem = phase["items"].to<JsonObject>();
    phaseItem["type"] = "object";
    for (const char *name : {"name", "phase"})
        stringProperty(phaseItem, name);
    integerProperty(phaseItem, "valve");
    numberProperty(phaseItem, "duration");
    numberProperty(phaseItem, "temperature");
    auto pump = phaseItem["properties"]["pump"].to<JsonObject>();
    pump["oneOf"].to<JsonArray>().add<JsonObject>()["type"] = "integer";
    auto advancedPump = pump["oneOf"].add<JsonObject>();
    advancedPump["type"] = "object";
    stringProperty(advancedPump, "target");
    numberProperty(advancedPump, "pressure");
    numberProperty(advancedPump, "flow");

    auto transition = objectSchema(phaseItem, "transition");
    for (const char *name : {"type", "target"})
        stringProperty(transition, name);
    numberProperty(transition, "duration");
    booleanProperty(transition, "adaptive");

    auto targets = phaseItem["properties"]["targets"].to<JsonObject>();
    targets["type"] = "array";
    auto target = targets["items"].to<JsonObject>();
    target["type"] = "object";
    stringProperty(target, "type");
    stringProperty(target, "operator");
    numberProperty(target, "value");

    phaseItem["additionalProperties"] = false;
    requiredFields(phaseItem, {"name", "phase", "valve", "duration", "temperature", "pump", "transition"});
    schema["additionalProperties"] = false;
    requiredFields(schema,
                   {"id", "label", "type", "description", "temperature", "dose", "favorite", "selected", "utility", "phases"});
}

inline void toolAnnotations(JsonObject tool) {
    auto annotations = tool["annotations"].to<JsonObject>();
    annotations["readOnlyHint"] = true;
    annotations["destructiveHint"] = false;
    annotations["idempotentHint"] = true;
    annotations["openWorldHint"] = false;
}

inline void addTool(JsonArray tools, const char *name, const char *title, const char *description) {
    auto tool = tools.add<JsonObject>();
    tool["name"] = name;
    tool["title"] = title;
    tool["description"] = description;
    toolAnnotations(tool);
}

class ToolCatalog {
  public:
    explicit ToolCatalog(ToolDataSource &source) : source(source) {}

    void list(JsonArray tools) const {
        addTool(tools, "get_machine_status", "Get machine status",
                "Read current temperatures, pressure, flow, operating mode, readiness, and selected profile.");
        auto tool = tools[tools.size() - 1].as<JsonObject>();
        emptyInputSchema(tool);
        auto output = objectSchema(tool, "outputSchema");
        numberProperty(output, "currentTemperatureC");
        numberProperty(output, "targetTemperatureC");
        numberProperty(output, "currentPressureBar");
        numberProperty(output, "targetPressureBar");
        numberProperty(output, "currentFlowMlS");
        numberProperty(output, "targetFlowMlS");
        integerProperty(output, "mode");
        stringProperty(output, "modeName");
        booleanProperty(output, "active");
        booleanProperty(output, "ready");
        stringProperty(output, "systemState");
        auto selected = objectSchema(output, "selectedProfile");
        stringProperty(selected, "id");
        stringProperty(selected, "label");
        selected["additionalProperties"] = false;
        requiredFields(selected, {"id", "label"});
        output["additionalProperties"] = false;
        requiredFields(output,
                       {"currentTemperatureC", "targetTemperatureC", "currentPressureBar", "targetPressureBar", "currentFlowMlS",
                        "targetFlowMlS", "mode", "modeName", "active", "ready", "systemState", "selectedProfile"});

        addTool(tools, "list_profiles", "List profiles", "List profile IDs, labels, and utility flags, sorted by stable ID.");
        tool = tools[tools.size() - 1].as<JsonObject>();
        emptyInputSchema(tool);
        output = objectSchema(tool, "outputSchema");
        auto profiles = output["properties"]["profiles"].to<JsonObject>();
        profiles["type"] = "array";
        profileSummarySchema(profiles["items"].to<JsonObject>());
        output["additionalProperties"] = false;
        requiredFields(output, {"profiles"});

        addTool(tools, "get_profile", "Get profile", "Read one complete brew profile by its stable ID.");
        tool = tools[tools.size() - 1].as<JsonObject>();
        auto input = objectSchema(tool, "inputSchema");
        stringProperty(input, "id", "Profile ID: 1-64 ASCII letters, digits, underscores, or hyphens.");
        input["properties"]["id"]["minLength"] = 1;
        input["properties"]["id"]["maxLength"] = 64;
        input["properties"]["id"]["pattern"] = "^[A-Za-z0-9_-]+$";
        input["additionalProperties"] = false;
        requiredFields(input, {"id"});
        output = objectSchema(tool, "outputSchema");
        profileSchema(objectSchema(output, "profile"));
        output["additionalProperties"] = false;
        requiredFields(output, {"profile"});

        addTool(tools, "list_recent_shots", "List recent shots",
                "List metadata for recent non-deleted shots, newest first; binary samples are not included.");
        tool = tools[tools.size() - 1].as<JsonObject>();
        input = objectSchema(tool, "inputSchema");
        integerProperty(input, "limit");
        input["properties"]["limit"]["description"] = "Number of shots to return (default 8).";
        input["properties"]["limit"]["minimum"] = 1;
        input["properties"]["limit"]["maximum"] = 20;
        input["properties"]["limit"]["default"] = 8;
        input["additionalProperties"] = false;
        output = objectSchema(tool, "outputSchema");
        auto shots = output["properties"]["shots"].to<JsonObject>();
        shots["type"] = "array";
        auto shot = shots["items"].to<JsonObject>();
        shot["type"] = "object";
        integerProperty(shot, "id");
        integerProperty(shot, "timestamp");
        integerProperty(shot, "durationMs");
        numberProperty(shot, "volumeGrams");
        integerProperty(shot, "rating");
        booleanProperty(shot, "completed");
        booleanProperty(shot, "hasNotes");
        auto profile = objectSchema(shot, "profile");
        stringProperty(profile, "id");
        stringProperty(profile, "label");
        profile["additionalProperties"] = false;
        requiredFields(profile, {"id", "label"});
        numberProperty(shot, "averageTemperatureC");
        numberProperty(shot, "maxPressureBar");
        numberProperty(shot, "averageFlowMlS");
        shot["additionalProperties"] = false;
        requiredFields(shot, {"id", "timestamp", "durationMs", "volumeGrams", "rating", "completed", "hasNotes", "profile",
                              "averageTemperatureC", "maxPressureBar", "averageFlowMlS"});
        output["additionalProperties"] = false;
        requiredFields(output, {"shots"});
    }

    ToolStatus call(const char *name, JsonObjectConst arguments, JsonDocument &output, std::string &error) {
        if (std::strcmp(name, "get_machine_status") == 0) {
            if (!validArguments(arguments, {}, error))
                return ToolStatus::ExecutionError;
            source.writeMachineStatus(output.to<JsonObject>());
            return ToolStatus::Success;
        }
        if (std::strcmp(name, "list_profiles") == 0) {
            if (!validArguments(arguments, {}, error) || !storageAvailable(error))
                return ToolStatus::ExecutionError;
            std::vector<ProfileSummary> profiles;
            if (!source.readProfiles(profiles, error))
                return ToolStatus::ExecutionError;
            std::sort(profiles.begin(), profiles.end(),
                      [](const ProfileSummary &a, const ProfileSummary &b) { return a.id < b.id; });
            auto result = output.to<JsonObject>()["profiles"].to<JsonArray>();
            for (const auto &profile : profiles) {
                auto item = result.add<JsonObject>();
                item["id"] = profile.id;
                item["label"] = profile.label;
                item["utility"] = profile.utility;
            }
            return ToolStatus::Success;
        }
        if (std::strcmp(name, "get_profile") == 0) {
            if (!validArguments(arguments, {"id"}, error) || !storageAvailable(error))
                return ToolStatus::ExecutionError;
            const char *id = arguments["id"];
            if (id == nullptr || !validProfileId(id)) {
                error = "id must be 1-64 ASCII letters, digits, underscores, or hyphens";
                return ToolStatus::ExecutionError;
            }
            return source.readProfile(id, objectSchema(output.to<JsonObject>(), "profile"), error) ? ToolStatus::Success
                                                                                                   : ToolStatus::ExecutionError;
        }
        if (std::strcmp(name, "list_recent_shots") == 0) {
            if (!validArguments(arguments, {"limit"}, error) || !storageAvailable(error))
                return ToolStatus::ExecutionError;
            if (!arguments["limit"].isNull() && !arguments["limit"].is<JsonInteger>()) {
                error = "limit must be an integer from 1 to 20";
                return ToolStatus::ExecutionError;
            }
            const int limit = arguments["limit"].isNull() ? 8 : arguments["limit"].as<int>();
            if (limit < 1 || limit > 20) {
                error = "limit must be an integer from 1 to 20";
                return ToolStatus::ExecutionError;
            }
            return listRecentShots(static_cast<size_t>(limit), output, error);
        }
        return ToolStatus::UnknownTool;
    }

  private:
    struct BufferRelease {
        void operator()(void *buffer) const { releaseBuffer(buffer); }
    };

    // The entries live on the heap (PSRAM on the module): 20 of them take 2.5 KB, too much for the 8 KB AsyncTCP stack
    // that runs every tool call.
    ToolStatus listRecentShots(size_t limit, JsonDocument &output, std::string &error) {
        const size_t bytes = limit * sizeof(ShotIndexEntry);
        std::unique_ptr<ShotIndexEntry, BufferRelease> entries(static_cast<ShotIndexEntry *>(allocateBuffer(bytes)));
        if (entries == nullptr) {
            error = "Out of memory";
            return ToolStatus::ExecutionError;
        }
        std::memset(entries.get(), 0, bytes);
        const size_t count = std::min(source.readRecentShots(entries.get(), limit), limit);
        auto result = output.to<JsonObject>()["shots"].to<JsonArray>();
        for (size_t i = 0; i < count; ++i) {
            const ShotIndexEntry &entry = entries.get()[i];
            auto item = result.add<JsonObject>();
            item["id"] = entry.id;
            item["timestamp"] = entry.timestamp;
            item["durationMs"] = entry.duration;
            item["volumeGrams"] = entry.volume / 10.0f;
            item["rating"] = entry.rating;
            item["completed"] = (entry.flags & SHOT_FLAG_COMPLETED) != 0;
            item["hasNotes"] = (entry.flags & SHOT_FLAG_HAS_NOTES) != 0;
            item["profile"]["id"] = boundedString(entry.profileId, sizeof(entry.profileId));
            item["profile"]["label"] = boundedString(entry.profileName, sizeof(entry.profileName));
            item["averageTemperatureC"] = entry.avgTemp / 10.0f;
            item["maxPressureBar"] = entry.maxPressure / 10.0f;
            item["averageFlowMlS"] = entry.avgFlow / 100.0f;
        }
        return ToolStatus::Success;
    }

    static bool validArguments(JsonObjectConst arguments, std::initializer_list<const char *> allowed, std::string &error) {
        if (arguments.isNull())
            return true;
        for (JsonPairConst field : arguments) {
            bool known = false;
            for (const char *name : allowed)
                known = known || std::strcmp(field.key().c_str(), name) == 0;
            if (!known) {
                error = "Unknown argument: ";
                error += field.key().c_str();
                return false;
            }
        }
        return true;
    }

    static bool validProfileId(const char *id) {
        const size_t length = std::strlen(id);
        if (length == 0 || length > 64)
            return false;
        for (size_t i = 0; i < length; ++i) {
            const unsigned char c = static_cast<unsigned char>(id[i]);
            if (!std::isalnum(c) && c != '_' && c != '-')
                return false;
        }
        return true;
    }

    static std::string boundedString(const char *value, size_t capacity) {
        size_t length = 0;
        while (length < capacity && value[length] != '\0')
            ++length;
        return std::string(value, length);
    }

    bool storageAvailable(std::string &error) const {
        if (!source.storageBusy())
            return true;
        error = "Profile and shot storage is unavailable during OTA";
        return false;
    }

    ToolDataSource &source;
};

} // namespace gm::mcp
