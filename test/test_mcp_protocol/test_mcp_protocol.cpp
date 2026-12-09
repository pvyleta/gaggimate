#include <unity.h>

#include <cmath>
#include <cstring>
#include <string>

#include "../../src/display/plugins/mcp/McpTools.h"

using namespace gm::mcp;

namespace {

class FakeSource : public ToolDataSource {
  public:
    bool busy = false;
    bool failProfiles = false;
    bool hugeProfile = false;
    size_t recentCount = 3;
    mutable size_t lastMaximum = 0;

    bool storageBusy() const override { return busy; }

    void writeMachineStatus(JsonObject output) override {
        output["currentTemperatureC"] = 93.5f;
        output["targetTemperatureC"] = 94.0f;
        output["currentPressureBar"] = 8.8f;
        output["targetPressureBar"] = 9.0f;
        output["currentFlowMlS"] = 1.4f;
        output["targetFlowMlS"] = 1.5f;
        output["mode"] = 1;
        output["modeName"] = "brew";
        output["active"] = true;
        output["ready"] = true;
        output["systemState"] = "ready";
        output["selectedProfile"]["id"] = "default";
        output["selectedProfile"]["label"] = "Default";
    }

    bool readProfiles(std::vector<ProfileSummary> &profiles, std::string &error) override {
        if (failProfiles) {
            error = "profile read failed";
            return false;
        }
        profiles = {{"z-last", "Last", false}, {"a-first", "First", false}, {"flush", "Flush", true}};
        return true;
    }

    bool readProfile(const char *id, JsonObject output, std::string &error) override {
        if (std::strcmp(id, "missing") == 0) {
            error = "Profile not found or invalid";
            return false;
        }
        output["id"] = id;
        output["label"] = hugeProfile ? std::string(25000, 'x') : "Default";
        output["type"] = "standard";
        output["description"] = "Test profile";
        output["temperature"] = 93;
        output["dose"] = 18;
        output["favorite"] = true;
        output["selected"] = false;
        output["utility"] = false;
        auto phase = output["phases"].to<JsonArray>().add<JsonObject>();
        phase["name"] = "Brew";
        phase["phase"] = "brew";
        phase["valve"] = 1;
        phase["duration"] = 30;
        phase["temperature"] = 0;
        phase["pump"] = 100;
        auto transition = phase["transition"].to<JsonObject>();
        transition["type"] = "instant";
        transition["target"] = "time";
        transition["duration"] = 0;
        transition["adaptive"] = false;
        return true;
    }

    size_t readRecentShots(ShotIndexEntry *entries, size_t maximum) override {
        lastMaximum = maximum;
        const size_t count = std::min(recentCount, maximum);
        for (size_t i = 0; i < count; ++i) {
            entries[i] = ShotIndexEntry{};
            entries[i].id = static_cast<uint32_t>(100 - i);
            entries[i].timestamp = 1700000000 + i;
            entries[i].duration = 28500;
            entries[i].volume = 362;
            entries[i].rating = 4;
            entries[i].flags = SHOT_FLAG_COMPLETED | SHOT_FLAG_HAS_NOTES;
            std::strcpy(entries[i].profileId, "default");
            std::strcpy(entries[i].profileName, "Default");
            entries[i].avgTemp = 935;
            entries[i].maxPressure = 91;
            entries[i].avgFlow = 145;
        }
        return count;
    }
};

struct Fixture {
    FakeSource source;
    ToolCatalog catalog;
    ServerHooks hooks;

    Fixture() : catalog(source) {
        hooks.serverVersion = "test-version";
        hooks.listTools = [this](JsonArray tools) { catalog.list(tools); };
        hooks.callTool = [this](const char *name, JsonObjectConst arguments, JsonDocument &output, std::string &error) {
            return catalog.call(name, arguments, output, error);
        };
    }

    Reply run(JsonDocument &request, JsonDocument &response, const char *toolName = nullptr) {
        const char *method = request["method"];
        const char *requestTool = request["params"]["name"];
        RequestHeaders headers{PROTOCOL_VERSION, method, toolName != nullptr ? toolName : requestTool};
        return handleRequest(request, headers, response, hooks);
    }
};

void baseRequest(JsonDocument &request, const char *method) {
    request["jsonrpc"] = "2.0";
    request["id"] = 7;
    request["method"] = method;
    auto meta = request["params"]["_meta"].to<JsonObject>();
    meta[META_PROTOCOL_VERSION] = PROTOCOL_VERSION;
    meta[META_CLIENT_CAPABILITIES].to<JsonObject>();
}

void toolRequest(JsonDocument &request, const char *name) {
    baseRequest(request, "tools/call");
    request["params"]["name"] = name;
    request["params"]["arguments"].to<JsonObject>();
}

void assertSuccess(const Reply &reply, JsonDocument &response) {
    TEST_ASSERT_EQUAL_INT(200, reply.httpStatus);
    TEST_ASSERT_EQUAL_INT(7, response["id"].as<int>());
    TEST_ASSERT_EQUAL_STRING("2.0", response["jsonrpc"]);
    TEST_ASSERT_TRUE(response["error"].isNull());
    TEST_ASSERT_EQUAL_STRING("complete", response["result"]["resultType"]);
    TEST_ASSERT_EQUAL_STRING("gaggimate", response["result"]["_meta"][META_SERVER_INFO]["name"]);
    TEST_ASSERT_EQUAL_STRING("GaggiMate", response["result"]["_meta"][META_SERVER_INFO]["title"]);
    TEST_ASSERT_EQUAL_STRING("test-version", response["result"]["_meta"][META_SERVER_INFO]["version"]);
}

void assertError(const Reply &reply, JsonDocument &response, int httpStatus, int code) {
    TEST_ASSERT_EQUAL_INT(httpStatus, reply.httpStatus);
    TEST_ASSERT_EQUAL_INT(code, response["error"]["code"].as<int>());
    TEST_ASSERT_TRUE(response["result"].isNull());
}

// operator[] reads a missing key and a null value the same way, so look at the keys themselves.
bool hasKey(JsonDocument &document, const char *key) {
    for (JsonPairConst field : document.as<JsonObjectConst>()) {
        if (std::strcmp(field.key().c_str(), key) == 0)
            return true;
    }
    return false;
}

void test_metadata_access() {
    JsonDocument request;
    baseRequest(request, "tools/list");
    JsonObjectConst params = request["params"].as<JsonObjectConst>();
    TEST_ASSERT_FALSE(params.isNull());
    TEST_ASSERT_EQUAL_size_t(1, params.size());
    TEST_ASSERT_TRUE(params["_meta"].is<JsonObjectConst>());
    TEST_ASSERT_TRUE(params["_meta"][META_PROTOCOL_VERSION].is<const char *>());
    TEST_ASSERT_TRUE(params["_meta"][META_CLIENT_CAPABILITIES].is<JsonObjectConst>());
    JsonObjectConst meta = params["_meta"].as<JsonObjectConst>();
    TEST_ASSERT_FALSE(meta.isNull());
    TEST_ASSERT_TRUE(meta[META_PROTOCOL_VERSION].is<const char *>());
    TEST_ASSERT_TRUE(meta[META_CLIENT_CAPABILITIES].is<JsonObjectConst>());
}

void test_discover() {
    Fixture fixture;
    JsonDocument request, response;
    baseRequest(request, "server/discover");
    Reply reply = fixture.run(request, response);
    assertSuccess(reply, response);
    TEST_ASSERT_EQUAL_STRING(PROTOCOL_VERSION, response["result"]["supportedVersions"][0]);
    TEST_ASSERT_TRUE(response["result"]["capabilities"]["tools"].is<JsonObject>());
    TEST_ASSERT_EQUAL_STRING("private", response["result"]["cacheScope"]);
    TEST_ASSERT_EQUAL_UINT32(300000, response["result"]["ttlMs"].as<uint32_t>());
}

void test_tool_list_is_deterministic_and_complete() {
    Fixture fixture;
    JsonDocument firstRequest, firstResponse, secondRequest, secondResponse;
    baseRequest(firstRequest, "tools/list");
    baseRequest(secondRequest, "tools/list");
    assertSuccess(fixture.run(firstRequest, firstResponse), firstResponse);
    assertSuccess(fixture.run(secondRequest, secondResponse), secondResponse);
    JsonArray tools = firstResponse["result"]["tools"].as<JsonArray>();
    TEST_ASSERT_EQUAL_size_t(4, tools.size());
    const char *names[] = {"get_machine_status", "list_profiles", "get_profile", "list_recent_shots"};
    for (size_t i = 0; i < tools.size(); ++i) {
        TEST_ASSERT_EQUAL_STRING(names[i], tools[i]["name"]);
        TEST_ASSERT_TRUE(tools[i]["annotations"]["readOnlyHint"].as<bool>());
        TEST_ASSERT_FALSE(tools[i]["annotations"]["openWorldHint"].as<bool>());
        TEST_ASSERT_EQUAL_STRING("object", tools[i]["inputSchema"]["type"]);
        TEST_ASSERT_EQUAL_STRING("object", tools[i]["outputSchema"]["type"]);
    }
    std::string first, second;
    serializeJson(firstResponse["result"]["tools"], first);
    serializeJson(secondResponse["result"]["tools"], second);
    TEST_ASSERT_EQUAL_STRING(first.c_str(), second.c_str());
    TEST_ASSERT_EQUAL_STRING("private", firstResponse["result"]["cacheScope"]);
    TEST_ASSERT_EQUAL_UINT32(300000, firstResponse["result"]["ttlMs"].as<uint32_t>());
}

void test_machine_status_has_structured_and_text_results() {
    Fixture fixture;
    JsonDocument request, response;
    toolRequest(request, "get_machine_status");
    assertSuccess(fixture.run(request, response), response);
    auto result = response["result"];
    TEST_ASSERT_FALSE(result["isError"].as<bool>());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 93.5, result["structuredContent"]["currentTemperatureC"].as<float>());
    TEST_ASSERT_EQUAL_STRING("brew", result["structuredContent"]["modeName"]);
    TEST_ASSERT_EQUAL_STRING("default", result["structuredContent"]["selectedProfile"]["id"]);
    TEST_ASSERT_EQUAL_STRING("text", result["content"][0]["type"]);
    JsonDocument text;
    TEST_ASSERT_TRUE(static_cast<bool>(deserializeJson(text, result["content"][0]["text"].as<const char *>())) == false);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 9.0, text["targetPressureBar"].as<float>());
}

void test_profiles_are_sorted_and_reduced_to_metadata() {
    Fixture fixture;
    JsonDocument request, response;
    toolRequest(request, "list_profiles");
    assertSuccess(fixture.run(request, response), response);
    auto profiles = response["result"]["structuredContent"]["profiles"];
    TEST_ASSERT_EQUAL_STRING("a-first", profiles[0]["id"]);
    TEST_ASSERT_EQUAL_STRING("flush", profiles[1]["id"]);
    TEST_ASSERT_EQUAL_STRING("z-last", profiles[2]["id"]);
    TEST_ASSERT_TRUE(profiles[1]["utility"].as<bool>());
    TEST_ASSERT_TRUE(profiles[0]["phases"].isNull());
}

void test_get_profile_and_execution_errors() {
    Fixture fixture;
    JsonDocument request, response;
    toolRequest(request, "get_profile");
    request["params"]["arguments"]["id"] = "default-1";
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_EQUAL_STRING("default-1", response["result"]["structuredContent"]["profile"]["id"]);

    request["params"]["arguments"]["id"] = "missing";
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    TEST_ASSERT_EQUAL_STRING("Profile not found or invalid", response["result"]["content"][0]["text"]);
}

void test_profile_id_is_bounded_and_cannot_be_a_path() {
    Fixture fixture;
    const char *invalid[] = {"", "../settings", "a/b", "has space", "dot.json"};
    for (const char *id : invalid) {
        JsonDocument request, response;
        toolRequest(request, "get_profile");
        request["params"]["arguments"]["id"] = id;
        assertSuccess(fixture.run(request, response), response);
        TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    }
    JsonDocument request, response;
    toolRequest(request, "get_profile");
    request["params"]["arguments"]["id"] = std::string(65, 'a');
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
}

void test_tool_arguments_reject_unknown_fields() {
    Fixture fixture;
    for (const char *name : {"get_machine_status", "list_profiles", "get_profile", "list_recent_shots"}) {
        JsonDocument request, response;
        toolRequest(request, name);
        request["params"]["arguments"]["unexpected"] = true;
        assertSuccess(fixture.run(request, response, name), response);
        TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    }
}

void test_recent_shot_default_limit_and_metadata() {
    Fixture fixture;
    fixture.source.recentCount = 20;
    JsonDocument request, response;
    toolRequest(request, "list_recent_shots");
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_EQUAL_size_t(8, fixture.source.lastMaximum);
    auto shots = response["result"]["structuredContent"]["shots"];
    TEST_ASSERT_EQUAL_size_t(8, shots.size());
    TEST_ASSERT_EQUAL_UINT32(100, shots[0]["id"].as<uint32_t>());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 36.2, shots[0]["volumeGrams"].as<float>());
    TEST_ASSERT_EQUAL_STRING("Default", shots[0]["profile"]["label"]);
    TEST_ASSERT_TRUE(shots[0]["hasNotes"].as<bool>());
    TEST_ASSERT_TRUE(shots[0]["samples"].isNull());

    request["params"]["arguments"]["limit"] = 20;
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_EQUAL_size_t(20, fixture.source.lastMaximum);
}

void test_recent_shot_limit_must_be_an_integer_in_range() {
    Fixture fixture;
    JsonDocument request, response;
    toolRequest(request, "list_recent_shots");
    for (int limit : {0, -1, 21}) {
        request["params"]["arguments"]["limit"] = limit;
        assertSuccess(fixture.run(request, response), response);
        TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    }
    request["params"]["arguments"]["limit"] = 1.5;
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    request["params"]["arguments"]["limit"] = "8";
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
}

void test_storage_calls_pause_during_ota_but_status_does_not() {
    Fixture fixture;
    fixture.source.busy = true;
    for (const char *name : {"list_profiles", "get_profile", "list_recent_shots"}) {
        JsonDocument request, response;
        toolRequest(request, name);
        if (std::strcmp(name, "get_profile") == 0)
            request["params"]["arguments"]["id"] = "default";
        assertSuccess(fixture.run(request, response, name), response);
        TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    }
    JsonDocument request, response;
    toolRequest(request, "get_machine_status");
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_FALSE(response["result"]["isError"].as<bool>());
}

void test_unknown_tool_is_a_json_rpc_error() {
    Fixture fixture;
    JsonDocument request, response;
    toolRequest(request, "make_coffee");
    assertError(fixture.run(request, response, "make_coffee"), response, 200, -32602);
}

void test_oversized_tool_output_becomes_an_execution_error() {
    Fixture fixture;
    fixture.source.hugeProfile = true;
    JsonDocument request, response;
    toolRequest(request, "get_profile");
    request["params"]["arguments"]["id"] = "huge";
    assertSuccess(fixture.run(request, response), response);
    TEST_ASSERT_TRUE(response["result"]["isError"].as<bool>());
    TEST_ASSERT_TRUE(response["result"]["structuredContent"].isNull());
}

void test_invalid_json_rpc_shapes() {
    Fixture fixture;
    JsonDocument response;
    {
        JsonDocument request;
        baseRequest(request, "tools/list");
        request["jsonrpc"] = "1.0";
        assertError(fixture.run(request, response), response, 400, -32600);
    }
    {
        JsonDocument request;
        baseRequest(request, "tools/list");
        request.remove("id");
        assertError(fixture.run(request, response), response, 400, -32600);
    }
    {
        JsonDocument request;
        baseRequest(request, "tools/list");
        request["id"] = 1.5;
        assertError(fixture.run(request, response), response, 400, -32600);
    }
    {
        JsonDocument request;
        baseRequest(request, "tools/list");
        request["params"] = JsonArray();
        assertError(fixture.run(request, response), response, 400, -32602);
    }
}

void test_required_metadata_is_validated() {
    Fixture fixture;
    JsonDocument response;
    for (const char *key : {META_PROTOCOL_VERSION, META_CLIENT_CAPABILITIES}) {
        JsonDocument request;
        baseRequest(request, "tools/list");
        request["params"]["_meta"].remove(key);
        assertError(fixture.run(request, response), response, 400, -32602);
    }
    JsonDocument request;
    baseRequest(request, "tools/list");
    request["params"]["_meta"][META_CLIENT_CAPABILITIES] = true;
    assertError(fixture.run(request, response), response, 400, -32602);
}

void test_unsupported_version_has_requested_and_supported_values() {
    Fixture fixture;
    JsonDocument request, response;
    baseRequest(request, "tools/list");
    request["params"]["_meta"][META_PROTOCOL_VERSION] = "2025-11-25";
    Reply reply = handleRequest(request, RequestHeaders{"2025-11-25", "tools/list", nullptr}, response, fixture.hooks);
    assertError(reply, response, 400, -32022);
    TEST_ASSERT_EQUAL_STRING("2025-11-25", response["error"]["data"]["requested"]);
    TEST_ASSERT_EQUAL_STRING(PROTOCOL_VERSION, response["error"]["data"]["supported"][0]);
}

void test_protocol_and_method_headers_must_match() {
    Fixture fixture;
    JsonDocument request, response;
    baseRequest(request, "tools/list");
    assertError(handleRequest(request, RequestHeaders{PROTOCOL_VERSION, "server/discover", nullptr}, response, fixture.hooks),
                response, 400, -32020);
    assertError(handleRequest(request, RequestHeaders{"wrong", "tools/list", nullptr}, response, fixture.hooks), response, 400,
                -32020);
    assertError(handleRequest(request, RequestHeaders{nullptr, "tools/list", nullptr}, response, fixture.hooks), response, 400,
                -32020);
    assertError(handleRequest(request, RequestHeaders{PROTOCOL_VERSION, nullptr, nullptr}, response, fixture.hooks), response,
                400, -32020);
}

void test_tool_name_header_must_match() {
    Fixture fixture;
    JsonDocument request, response;
    toolRequest(request, "get_machine_status");
    assertError(handleRequest(request, RequestHeaders{PROTOCOL_VERSION, "tools/call", "list_profiles"}, response, fixture.hooks),
                response, 400, -32020);
    assertError(handleRequest(request, RequestHeaders{PROTOCOL_VERSION, "tools/call", nullptr}, response, fixture.hooks),
                response, 400, -32020);
}

void test_unknown_method_and_bad_tool_arguments_shape() {
    Fixture fixture;
    JsonDocument request, response;
    baseRequest(request, "resources/list");
    assertError(fixture.run(request, response), response, 404, -32601);
    TEST_ASSERT_EQUAL_INT(7, response["id"].as<int>());

    request.clear();
    toolRequest(request, "get_machine_status");
    request["params"]["arguments"].to<JsonArray>();
    assertError(fixture.run(request, response, "get_machine_status"), response, 200, -32602);
}

void test_legacy_initialize_names_the_supported_version() {
    Fixture fixture;
    JsonDocument request, response;
    TEST_ASSERT_FALSE(deserializeJson(request, R"({"jsonrpc":"2.0","id":7,"method":"initialize","params":{
        "protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"legacy","version":"1.0"}}})"));
    // Older clients send neither the 2026-07-28 metadata nor its headers.
    assertError(handleRequest(request, RequestHeaders{}, response, fixture.hooks), response, 400, -32022);
    TEST_ASSERT_EQUAL_INT(7, response["id"].as<int>());
    TEST_ASSERT_EQUAL_STRING("2.0", response["jsonrpc"]);
    TEST_ASSERT_EQUAL_STRING("2025-11-25", response["error"]["data"]["requested"]);
    TEST_ASSERT_EQUAL_size_t(1, response["error"]["data"]["supported"].size());
    TEST_ASSERT_EQUAL_STRING(PROTOCOL_VERSION, response["error"]["data"]["supported"][0]);
}

void test_initialize_without_a_version_names_the_supported_version() {
    Fixture fixture;
    for (const char *body : {R"({"jsonrpc":"2.0","id":7,"method":"initialize","params":{"capabilities":{}}})",
                             R"({"jsonrpc":"2.0","id":7,"method":"initialize","params":{"protocolVersion":20251125}})",
                             R"({"jsonrpc":"2.0","id":7,"method":"initialize"})"}) {
        JsonDocument request, response;
        TEST_ASSERT_FALSE(deserializeJson(request, body));
        assertError(handleRequest(request, RequestHeaders{}, response, fixture.hooks), response, 400, -32022);
        TEST_ASSERT_EQUAL_INT(7, response["id"].as<int>());
        TEST_ASSERT_EQUAL_STRING("", response["error"]["data"]["requested"]);
        TEST_ASSERT_EQUAL_STRING(PROTOCOL_VERSION, response["error"]["data"]["supported"][0]);
    }
}

void test_parse_error_has_no_id() {
    JsonDocument response;
    response["stale"] = true;
    writeParseError(response);
    TEST_ASSERT_FALSE(hasKey(response, "id"));
    TEST_ASSERT_FALSE(hasKey(response, "stale"));
    TEST_ASSERT_EQUAL_STRING("2.0", response["jsonrpc"]);
    TEST_ASSERT_EQUAL_INT(-32700, response["error"]["code"].as<int>());
}

void test_notification_gets_an_error_without_id() {
    Fixture fixture;
    JsonDocument request, response;
    baseRequest(request, "tools/list");
    request.remove("id");
    assertError(fixture.run(request, response), response, 400, -32600);
    TEST_ASSERT_FALSE(hasKey(response, "id"));
    TEST_ASSERT_EQUAL_STRING("2.0", response["jsonrpc"]);
}

void test_null_id_gets_an_error_without_id() {
    Fixture fixture;
    JsonDocument request, response;
    baseRequest(request, "tools/list");
    request["id"] = nullptr;
    TEST_ASSERT_TRUE(hasKey(request, "id"));
    assertError(fixture.run(request, response), response, 400, -32600);
    TEST_ASSERT_FALSE(hasKey(response, "id"));
    TEST_ASSERT_EQUAL_STRING("2.0", response["jsonrpc"]);
}

void test_transport_errors_are_json_rpc_errors_without_id() {
    const struct {
        const char *body;
        int code;
    } errors[] = {{TRANSPORT_ORIGIN_NOT_ALLOWED, -32600}, {TRANSPORT_METHOD_NOT_ALLOWED, -32600},
                  {TRANSPORT_WRONG_CONTENT_TYPE, -32600}, {TRANSPORT_BODY_TOO_LARGE, -32600},
                  {TRANSPORT_INVALID_CHUNKS, -32600},     {TRANSPORT_OUT_OF_MEMORY, -32603}};
    for (const auto &error : errors) {
        JsonDocument response;
        TEST_ASSERT_FALSE(deserializeJson(response, error.body));
        TEST_ASSERT_EQUAL_STRING("2.0", response["jsonrpc"]);
        TEST_ASSERT_EQUAL_INT(error.code, response["error"]["code"].as<int>());
        TEST_ASSERT_TRUE(response["error"]["message"].is<const char *>());
        TEST_ASSERT_FALSE(hasKey(response, "id"));
        TEST_ASSERT_EQUAL_size_t(2, response.size());
    }
}

void test_origin_matching() {
    TEST_ASSERT_TRUE(originMatchesHost("http://gaggimate.local", "gaggimate.local"));
    TEST_ASSERT_TRUE(originMatchesHost("HTTP://GaggiMate.local:80", "gaggimate.local"));
    TEST_ASSERT_TRUE(originMatchesHost("http://127.0.0.1:8080", "127.0.0.1:8080"));
    TEST_ASSERT_FALSE(originMatchesHost("https://gaggimate.local", "gaggimate.local"));
    TEST_ASSERT_FALSE(originMatchesHost("http://gaggimate.local:81", "gaggimate.local"));
    TEST_ASSERT_FALSE(originMatchesHost("http://gaggimate.local.evil.test", "gaggimate.local"));
    TEST_ASSERT_FALSE(originMatchesHost("http://gaggimate.local/path", "gaggimate.local"));
    TEST_ASSERT_FALSE(originMatchesHost(nullptr, "gaggimate.local"));
    TEST_ASSERT_FALSE(originMatchesHost("http://gaggimate.local", nullptr));
}

} // namespace

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_metadata_access);
    RUN_TEST(test_discover);
    RUN_TEST(test_tool_list_is_deterministic_and_complete);
    RUN_TEST(test_machine_status_has_structured_and_text_results);
    RUN_TEST(test_profiles_are_sorted_and_reduced_to_metadata);
    RUN_TEST(test_get_profile_and_execution_errors);
    RUN_TEST(test_profile_id_is_bounded_and_cannot_be_a_path);
    RUN_TEST(test_tool_arguments_reject_unknown_fields);
    RUN_TEST(test_recent_shot_default_limit_and_metadata);
    RUN_TEST(test_recent_shot_limit_must_be_an_integer_in_range);
    RUN_TEST(test_storage_calls_pause_during_ota_but_status_does_not);
    RUN_TEST(test_unknown_tool_is_a_json_rpc_error);
    RUN_TEST(test_oversized_tool_output_becomes_an_execution_error);
    RUN_TEST(test_invalid_json_rpc_shapes);
    RUN_TEST(test_required_metadata_is_validated);
    RUN_TEST(test_unsupported_version_has_requested_and_supported_values);
    RUN_TEST(test_protocol_and_method_headers_must_match);
    RUN_TEST(test_tool_name_header_must_match);
    RUN_TEST(test_unknown_method_and_bad_tool_arguments_shape);
    RUN_TEST(test_legacy_initialize_names_the_supported_version);
    RUN_TEST(test_initialize_without_a_version_names_the_supported_version);
    RUN_TEST(test_parse_error_has_no_id);
    RUN_TEST(test_notification_gets_an_error_without_id);
    RUN_TEST(test_null_id_gets_an_error_without_id);
    RUN_TEST(test_transport_errors_are_json_rpc_errors_without_id);
    RUN_TEST(test_origin_matching);
    return UNITY_END();
}
