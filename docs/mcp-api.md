# Native MCP API

GaggiMate builds with `GM_MCP_SERVER` expose a Model Context Protocol (MCP) server directly from the display module. No companion computer, Python/Node bridge, or BlackPill firmware support is needed. The feature is currently enabled in `display-headless-n16r8` and `display-sim`; stock display and controller builds do not include it.

## Endpoint and compatibility

- URL on the machine: `http://gaggimate.local/mcp` (or the module's current LAN IP address).
- Transport: HTTP `POST`, one JSON-RPC 2.0 request and one immediate `application/json` response. Clients send `Accept: application/json, text/event-stream`, as Streamable HTTP requires; the server always answers with `application/json`.
- Protocol revision: **`2026-07-28` only**.
- Supported methods: `server/discover`, `tools/list`, and `tools/call`.
- Request-body limit: **16 KB**. Response limit: **64 KB**; an individual tool's structured result is additionally limited to 24 KB before its text copy is added.
- Other HTTP methods return 405 with `Allow: POST`. Wrong content type returns 415, and oversized bodies return 413. These errors, and 403 for a rejected `Origin`, have a JSON-RPC error body without `id` (code `-32600`; `-32603` for a 500 out-of-memory error), because the server sends them before it reads the request.

This revision does **not** use `initialize`, `notifications/initialized`, `ping`, `Mcp-Session-Id`, protocol sessions, GET streams, SSE, resources, prompts, or subscriptions. Clients implementing only older initialization-based MCP revisions need a separate compatibility implementation; this endpoint does not emulate one. An `initialize` request gets HTTP 400 with JSON-RPC `-32022` (unsupported protocol version): `error.data.supported` is `["2026-07-28"]`, and `error.data.requested` echoes `params.protocolVersion`, or is empty when that is missing. A client that speaks both eras can retry with `2026-07-28`.

For a client whose HTTP-server configuration uses a URL, the endpoint value is:

```json
{
  "mcpServers": {
    "gaggimate": {
      "type": "http",
      "url": "http://gaggimate.local/mcp"
    }
  }
}
```

The exact configuration location and supported MCP revision depend on the client. Use a current MCP Inspector or client that explicitly supports revision `2026-07-28`.

## Required request fields and headers

Every request has an object `params` containing `_meta`. The metadata must contain the protocol version and a client-capabilities object. HTTP headers must agree with the body. `tools/call` also requires `Mcp-Name` to match `params.name`.

Example discovery request:

```http
POST /mcp HTTP/1.1
Host: gaggimate.local
Content-Type: application/json
Accept: application/json, text/event-stream
MCP-Protocol-Version: 2026-07-28
Mcp-Method: server/discover

{
  "jsonrpc": "2.0",
  "id": 1,
  "method": "server/discover",
  "params": {
    "_meta": {
      "io.modelcontextprotocol/protocolVersion": "2026-07-28",
      "io.modelcontextprotocol/clientCapabilities": {}
    }
  }
}
```

Manual checks with `curl` (Git Bash or another POSIX shell) should send the same `Accept` header, so that they take the same path through the web server as real clients:

```sh
curl -s http://gaggimate.local/mcp   -H 'Content-Type: application/json'   -H 'Accept: application/json, text/event-stream'   -H 'MCP-Protocol-Version: 2026-07-28'   -H 'Mcp-Method: server/discover'   -d '{"jsonrpc":"2.0","id":1,"method":"server/discover","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}'
```

Successful results include `resultType: "complete"`. Discovery and tool-list results include `cacheScope` and `ttlMs`; tool calls include `structuredContent`, `isError`, and a JSON-formatted text item in `content` for clients that use text results. Result metadata identifies the server as `gaggimate` / `GaggiMate` and includes the display firmware version.

Header/body mismatches return JSON-RPC `-32020`; unsupported versions return `-32022` with requested and supported versions; unknown methods return `-32601`; unknown tools return `-32602`. Malformed JSON returns `-32700`. An error for a request whose id cannot be read (malformed JSON, a notification without `id`, `"id": null`, or an id that is neither a string nor an integer) omits `id`: the MCP schema makes the id of an error response optional, not nullable. Invalid tool arguments and recoverable read failures are successful JSON-RPC responses whose tool result has `isError: true`.

## Read-only tools

| Tool | Arguments | Result |
|---|---|---|
| `get_machine_status` | None | Current/target temperature (°C), pressure (bar), pump flow (ml/s), numeric and named mode, active/ready flags, system state, and selected profile ID/label |
| `list_profiles` | None | Profiles sorted by stable ID, with `id`, `label`, and `utility` only |
| `get_profile` | `id`: required string | Complete profile serialized by the firmware's existing profile writer |
| `list_recent_shots` | Optional integer `limit`, default 8, range 1–20 | Recent non-deleted shot metadata, newest first: identity, time, duration, volume, rating, flags, profile identity, and aggregate temperature/pressure/flow |

Profile IDs accepted by `get_profile` are 1–64 ASCII letters, digits, underscores, or hyphens. Paths and arbitrary filenames are rejected. Recent-shot responses do not include binary samples or shot-note contents. Profile and shot reads return a tool execution error while OTA is in progress; machine-status reads remain available.

Every tool has a strict input schema, an output schema, and read-only, non-destructive, idempotent, closed-world annotations.

## Security boundary

The service shares the existing port-80 LAN listener. It has no authentication and is **not safe to expose to the Internet**. Do not port-forward it or put it on an untrusted network. The first implementation exposes no machine control, writes, settings, Wi-Fi credentials, arbitrary files, controller console, OTA, or autotune operations.

An absent `Origin` header is accepted for native MCP clients. A browser-supplied origin must use HTTP and match the configured mDNS hostname (with or without `.local`), the current station IP, or the AP address; an explicit port 80 is also accepted. The simulator additionally accepts localhost/127.0.0.1 on port 8080. Other origins return 403. The endpoint does not add permissive CORS headers.
