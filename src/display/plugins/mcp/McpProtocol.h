#pragma once

#include <ArduinoJson.h>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>

#ifdef ARDUINO
#include <display/util/PsramAllocator.h>
#include <display/util/PsramStlAllocator.h>
#endif

namespace gm::mcp {

inline constexpr const char *PROTOCOL_VERSION = "2026-07-28";
inline constexpr const char *META_PROTOCOL_VERSION = "io.modelcontextprotocol/protocolVersion";
inline constexpr const char *META_CLIENT_CAPABILITIES = "io.modelcontextprotocol/clientCapabilities";
inline constexpr const char *META_SERVER_INFO = "io.modelcontextprotocol/serverInfo";

// allocateBuffer returns nullptr when memory runs out; it never aborts. On the module it tries PSRAM first.
#ifdef ARDUINO
using Text = std::basic_string<char, std::char_traits<char>, PsramStlAllocator<char>>;
inline void *allocateBuffer(size_t size) { return psramAllocator.allocate(size); }
inline void releaseBuffer(void *buffer) { psramAllocator.deallocate(buffer); }
#else
using Text = std::string;
inline void *allocateBuffer(size_t size) { return std::malloc(size); }
inline void releaseBuffer(void *buffer) { std::free(buffer); }
#endif

// Bodies of the errors the HTTP layer sends before it reads the JSON-RPC request. The request id is unknown at that
// point, so these errors carry no id; the MCP schema makes the id of an error response optional, not nullable.
inline constexpr const char *TRANSPORT_ORIGIN_NOT_ALLOWED =
    R"({"jsonrpc":"2.0","error":{"code":-32600,"message":"Origin not allowed"}})";
inline constexpr const char *TRANSPORT_METHOD_NOT_ALLOWED =
    R"({"jsonrpc":"2.0","error":{"code":-32600,"message":"Method not allowed"}})";
inline constexpr const char *TRANSPORT_WRONG_CONTENT_TYPE =
    R"({"jsonrpc":"2.0","error":{"code":-32600,"message":"Content-Type must be application/json"}})";
inline constexpr const char *TRANSPORT_BODY_TOO_LARGE =
    R"({"jsonrpc":"2.0","error":{"code":-32600,"message":"Request body exceeds 16 KB"}})";
inline constexpr const char *TRANSPORT_INVALID_CHUNKS =
    R"({"jsonrpc":"2.0","error":{"code":-32600,"message":"Invalid request body chunks"}})";
inline constexpr const char *TRANSPORT_OUT_OF_MEMORY = R"({"jsonrpc":"2.0","error":{"code":-32603,"message":"Out of memory"}})";

struct RequestHeaders {
    const char *protocolVersion = nullptr;
    const char *method = nullptr;
    const char *name = nullptr;
};

struct Reply {
    int httpStatus = 200;
};

enum class ToolStatus { Success, ExecutionError, UnknownTool };

using ToolLister = std::function<void(JsonArray tools)>;
using ToolExecutor =
    std::function<ToolStatus(const char *name, JsonObjectConst arguments, JsonDocument &output, std::string &error)>;

struct ServerHooks {
    const char *serverVersion = "unknown";
    ToolLister listTools;
    ToolExecutor callTool;
};

inline bool validId(JsonVariantConst id) { return id.is<JsonInteger>() || id.is<const char *>(); }

inline bool printableHeader(const char *value) {
    if (value == nullptr || *value == '\0')
        return false;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(value); *p != '\0'; ++p) {
        if (*p < 0x20 || *p > 0x7e)
            return false;
    }
    return true;
}

inline bool asciiEqual(const char *left, const char *right) {
    if (left == nullptr || right == nullptr)
        return false;
    while (*left != '\0' && *right != '\0') {
        const unsigned char a = static_cast<unsigned char>(*left++);
        const unsigned char b = static_cast<unsigned char>(*right++);
        if (std::tolower(a) != std::tolower(b))
            return false;
    }
    return *left == '\0' && *right == '\0';
}

inline bool asciiEqualN(const char *left, const char *right, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        if (left[i] == '\0' || right[i] == '\0' ||
            std::tolower(static_cast<unsigned char>(left[i])) != std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    }
    return true;
}

inline bool originMatchesHost(const char *origin, const char *host) {
    if (origin == nullptr || host == nullptr || *host == '\0')
        return false;
    constexpr size_t schemeLength = 7;
    if (!asciiEqualN(origin, "http://", schemeLength))
        return false;
    const char *authority = origin + schemeLength;
    if (asciiEqual(authority, host))
        return true;
    const size_t hostLength = std::strlen(host);
    return std::strlen(authority) == hostLength + 3 && asciiEqualN(authority, host, hostLength) &&
           std::strcmp(authority + hostLength, ":80") == 0;
}

inline void writeError(JsonDocument &response, int code, const char *message) {
    response["jsonrpc"] = "2.0";
    auto error = response["error"].to<JsonObject>();
    error["code"] = code;
    error["message"] = message;
}

// Errors for requests whose id cannot be read omit the id.
inline void writeParseError(JsonDocument &response) {
    response.clear();
    writeError(response, -32700, "Parse error");
}

inline void addResultMeta(JsonObject result, const char *serverVersion) {
    auto server = result["_meta"][META_SERVER_INFO].to<JsonObject>();
    server["name"] = "gaggimate";
    server["title"] = "GaggiMate";
    server["version"] = serverVersion;
}

inline JsonObject startResult(JsonDocument &response, const char *serverVersion) {
    auto result = response["result"].to<JsonObject>();
    result["resultType"] = "complete";
    addResultMeta(result, serverVersion);
    return result;
}

inline Reply invalidRequest(JsonDocument &response, const char *message = "Invalid Request") {
    writeError(response, -32600, message);
    return {400};
}

inline Reply invalidParams(JsonDocument &response, const char *message, int httpStatus = 400) {
    writeError(response, -32602, message);
    return {httpStatus};
}

inline Reply headerMismatch(JsonDocument &response, const char *message) {
    writeError(response, -32020, message);
    return {400};
}

inline Reply unsupportedVersion(JsonDocument &response, const char *requested) {
    writeError(response, -32022, "Unsupported protocol version");
    auto data = response["error"]["data"].to<JsonObject>();
    data["requested"] = requested;
    data["supported"].to<JsonArray>().add(PROTOCOL_VERSION);
    return {400};
}

inline void writeToolText(JsonObject result, JsonVariantConst output) {
    struct Writer {
        Text text;
        size_t write(uint8_t value) {
            text.push_back(static_cast<char>(value));
            return 1;
        }
        size_t write(const uint8_t *data, size_t size) {
            text.append(reinterpret_cast<const char *>(data), size);
            return size;
        }
    } writer;
    serializeJson(output, writer);
    auto content = result["content"].to<JsonArray>().add<JsonObject>();
    content["type"] = "text";
    content["text"] = writer.text.c_str();
}

inline Reply handleRequestUnchecked(JsonDocument &request, const RequestHeaders &headers, JsonDocument &response,
                                    const ServerHooks &hooks) {
    response.clear();
    if (!request.is<JsonObject>() || !request["jsonrpc"].is<const char *>() ||
        std::strcmp(request["jsonrpc"].as<const char *>(), "2.0") != 0 || !request["method"].is<const char *>() ||
        request["method"].as<const char *>()[0] == '\0' || !validId(request["id"]))
        return invalidRequest(response);

    response["jsonrpc"] = "2.0";
    response["id"] = request["id"];
    const char *method = request["method"].as<const char *>();
    // initialize belongs to the older revisions. A server that supports only 2026-07-28 should name the versions it
    // supports in any error it returns to an initialize request (MCP 2026-07-28, versioning).
    if (std::strcmp(method, "initialize") == 0) {
        JsonVariantConst requested = request["params"]["protocolVersion"];
        return unsupportedVersion(response, requested.is<const char *>() ? requested.as<const char *>() : "");
    }
    if (!request["params"].is<JsonObject>())
        return invalidParams(response, "Params must be an object");
    JsonObjectConst params = request["params"].as<JsonObjectConst>();

    if (!params["_meta"].is<JsonObjectConst>() || !params["_meta"][META_PROTOCOL_VERSION].is<const char *>() ||
        !params["_meta"][META_CLIENT_CAPABILITIES].is<JsonObjectConst>())
        return invalidParams(response, "Required MCP request metadata is missing or invalid");
    JsonObjectConst meta = params["_meta"].as<JsonObjectConst>();

    const char *requestedVersion = meta[META_PROTOCOL_VERSION].as<const char *>();
    if (std::strcmp(requestedVersion, PROTOCOL_VERSION) != 0)
        return unsupportedVersion(response, requestedVersion);
    if (!printableHeader(headers.protocolVersion) || std::strcmp(headers.protocolVersion, requestedVersion) != 0)
        return headerMismatch(response, "MCP-Protocol-Version header is missing or does not match the request");
    if (!printableHeader(headers.method) || std::strcmp(headers.method, method) != 0)
        return headerMismatch(response, "Mcp-Method header is missing or does not match the request");

    if (std::strcmp(method, "server/discover") == 0) {
        auto result = startResult(response, hooks.serverVersion);
        result["supportedVersions"].to<JsonArray>().add(PROTOCOL_VERSION);
        result["capabilities"]["tools"].to<JsonObject>();
        result["cacheScope"] = "private";
        result["ttlMs"] = 300000;
        result["instructions"] = "Read-only access to GaggiMate status, profiles, and recent-shot metadata.";
        return {};
    }

    if (std::strcmp(method, "tools/list") == 0) {
        if (!params["cursor"].isNull())
            return invalidParams(response, "No pagination cursor is available for this complete tool list", 200);
        auto result = startResult(response, hooks.serverVersion);
        result["cacheScope"] = "private";
        result["ttlMs"] = 300000;
        if (hooks.listTools)
            hooks.listTools(result["tools"].to<JsonArray>());
        else
            result["tools"].to<JsonArray>();
        return {};
    }

    if (std::strcmp(method, "tools/call") == 0) {
        if (!params["name"].is<const char *>() || params["name"].as<const char *>()[0] == '\0')
            return invalidParams(response, "Tool name must be a non-empty string", 200);
        const char *name = params["name"].as<const char *>();
        if (!printableHeader(headers.name) || std::strcmp(headers.name, name) != 0)
            return headerMismatch(response, "Mcp-Name header is missing or does not match the tool name");
        if (!params["arguments"].isNull() && !params["arguments"].is<JsonObjectConst>())
            return invalidParams(response, "Tool arguments must be an object", 200);
        if (!hooks.callTool)
            return invalidParams(response, "Unknown tool", 200);
        JsonObjectConst arguments = params["arguments"].as<JsonObjectConst>();

#ifdef ARDUINO
        JsonDocument output(&psramAllocator);
#else
        JsonDocument output;
#endif
        std::string error;
        ToolStatus status = hooks.callTool(name, arguments, output, error);
        constexpr size_t MAX_TOOL_OUTPUT_BYTES = 24 * 1024;
        if (status == ToolStatus::Success &&
            (output.overflowed() || !output.is<JsonObject>() || measureJson(output) > MAX_TOOL_OUTPUT_BYTES)) {
            output.clear();
            error = "Tool response exceeds the embedded server limit";
            status = ToolStatus::ExecutionError;
        }
        if (status == ToolStatus::UnknownTool)
            return invalidParams(response, "Unknown tool", 200);

        auto result = startResult(response, hooks.serverVersion);
        result["isError"] = status == ToolStatus::ExecutionError;
        if (status == ToolStatus::ExecutionError) {
            auto content = result["content"].to<JsonArray>().add<JsonObject>();
            content["type"] = "text";
            content["text"] = error.empty() ? "Tool execution failed" : error;
            return {};
        }
        result["structuredContent"] = output;
        writeToolText(result, output);
        return {};
    }

    writeError(response, -32601, "Method not found");
    return {404};
}

inline Reply handleRequest(JsonDocument &request, const RequestHeaders &headers, JsonDocument &response,
                           const ServerHooks &hooks) {
    Reply reply = handleRequestUnchecked(request, headers, response, hooks);
    if (!response.overflowed())
        return reply;
    response.clear();
    if (validId(request["id"]))
        response["id"] = request["id"];
    writeError(response, -32603, "Response exceeds available memory");
    return {500};
}

} // namespace gm::mcp
