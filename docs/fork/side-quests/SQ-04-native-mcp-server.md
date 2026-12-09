# SQ-04: Native MCP server on the ESP32

| | |
|---|---|
| Status | parked |
| Opened | 2026-12-07 |
| Owner at the machine | stage 2 only |
| Touches | ESP32 display/headless firmware and host tests; no controller or web UI changes |

**Parked 2026-12-09 by the owner.** The code is on the branch `sq-04-native-mcp` of `origin` (commit `0cc6cd2`, based on `6d90292` of 2026-12-07), as it stood: stage 1 written and host-tested, never flashed, no MCP client run. Nothing of it is on `master`. How to pick it up again: [SQ-04/HANDOVER.md](SQ-04/HANDOVER.md). The implementation card is [T-29](../tasks/T-29.md).

## 1. The question

The owner asked for "implementation of the MCP on the ESP directly". The machine should expose a native Model
Context Protocol (MCP) endpoint without a companion Python/Node server. Start with useful read-only machine data;
AI-controlled brewing and profile changes are not part of the first implementation.

## 2. What we know

- **VERIFIED:** MCP is a protocol adapter, not an LLM running on the ESP32. A client can connect directly to a
  Streamable HTTP endpoint on the display module. The BlackPill controller needs no MCP implementation.
- **VERIFIED:** the display firmware already runs `ESPAsyncWebServer` on port 80 and ArduinoJson is already a
  dependency (`src/display/plugins/WebUIPlugin.cpp:39`, `src/display/plugins/WebUIPlugin.cpp:161`,
  `platformio.ini:56`). Plugins can register HTTP routes through `webui:server:register`
  (`src/display/plugins/WebUIPlugin.cpp:269`, example in
  `src/display/plugins/mahlkonig/MahlkonigPlugin.cpp:39`).
- **VERIFIED:** existing firmware APIs provide status (`Controller.h:64`), profile reads (`ProfileManager.h:23`),
  and bounded recent-shot metadata (`ShotHistoryPlugin.h:45`). Binary shot-log decoding is not needed for stage 1.
- **VERIFIED:** large JSON documents already use `psramAllocator`; WebSocket profile responses do this to avoid
  fragmenting internal RAM (`src/display/plugins/WebSocketHandler.cpp:326`). AsyncTCP runs on core 0 with an 8192-byte
  stack (`platformio.ini:44`). MCP handlers run in that network context, not on a new unrestricted worker task.
- **VERIFIED:** the current stable MCP revision read on 2026-12-07 is `2026-07-28`. Its Streamable HTTP transport
  uses POST, permits a single `application/json` response instead of SSE, removes protocol sessions and standalone
  GET streams, and requires `server/discover`, per-request version metadata, and `Mcp-Method`/`Mcp-Name` header
  validation. The old `initialize` handshake and `ping` belong to earlier revisions, not this one. Official sources:
  - https://modelcontextprotocol.io/specification/2026-07-28/basic/lifecycle
  - https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/streamable-http
  - https://modelcontextprotocol.io/specification/2026-07-28/server/tools
- **VERIFIED:** community external MCP servers already exist, but no native implementation was found in this checkout
  or upstream on 2026-12-07. They are useful references for tool shapes, not embedded protocol implementations:
  - https://github.com/julianleopold/gaggimate-mcp
  - https://github.com/Matvey-Kuk/gaggimate-mcp
- **DERIVED:** a separate plugin behind `GM_MCP_SERVER`, enabled first for `display-headless-n16r8`, is the smallest
  isolated implementation and leaves stock firmware unchanged.

## 3. The idea

Expose `POST http://gaggimate.local/mcp` from the ESP32 display firmware:

```text
MCP client / AI assistant -> HTTP + JSON-RPC -> MCP plugin -> existing display firmware APIs
                                                        -> existing UART link -> BlackPill
```

Stage 1 implements only current MCP revision `2026-07-28`, with immediate JSON responses and no SSE, sessions,
subscriptions, resources, prompts, or legacy handshake. Implement `server/discover`, `tools/list`, and `tools/call`.
Do not add `initialize` or `ping` from older examples.

Initial tools, all read-only:

| Tool | Result |
|---|---|
| `get_machine_status` | Current/target temperature, pressure, flow, mode, active/ready/system state, selected profile identity |
| `list_profiles` | Stable, deterministic list of profile IDs, labels, and utility flags; not every full profile |
| `get_profile` | One validated profile selected by its `id` argument |
| `list_recent_shots` | Bounded recent-shot index metadata; default 8, maximum 20; no binary samples |

Return `structuredContent`, an output schema, and the compatibility text copy recommended by the MCP tools
specification. Validate every argument and cap request/response sizes. Do not expose `/api/settings`, credentials,
Wi-Fi details, controller consoles, OTA operations, or arbitrary filesystem reads.

### Compatibility boundary

Clients implementing MCP `2025-11-25` or earlier expect an initialization-based protocol. Do not silently mix those
rules into the modern endpoint. First verify stage 1 with a current MCP Inspector/client. If the owner's chosen client
requires legacy MCP, record that and create a separate follow-up T-card for deliberate dual-era support.

## 4. Stages

### Stage 0: Protocol and integration design

- **Needs:** no hardware.
- **Do:** identify the current protocol, firmware entry points, safe initial tools, and verification path.
- **Done when:** this brief and an implementation card exist.
- **Result (2026-12-07):** done; implementation is T-29.

### Stage 1: Native read-only server (T-29)

- **Needs:** agent only; no machine or mains work.
- **Do:** implement the endpoint and four tools behind `GM_MCP_SERVER`, host-test protocol validation and tool
  behavior, and exercise real MCP calls through the desktop simulator where practical. Follow T-29 for the exact
  build, compatibility, security, and documentation gates.
- **Done when:** T-29 is done, including an actual MCP client discovering and calling every tool; host tests and all
  required firmware builds pass, with stock binaries unchanged.

### Stage 2: On-module verification

- **Needs:** owner at the machine; module USB only, mains unplugged for flashing; no BlackPill/ST-Link work.
- **Do:** flash only `display-headless-n16r8`, connect a current MCP Inspector/client over Wi-Fi, discover and call
  every tool, try malformed/oversized requests, and confirm the normal web UI and controller link still work. Record
  free heap and any AsyncTCP/watchdog issues. Any powered-machine test requires PLAN section 3; none is needed merely
  to prove MCP connectivity.
- **Done when:** results are recorded as BENCH facts, no settings or private values entered the repo, and the module
  remains usable normally.

### Stage 3: Mutating tools, only after a separate owner request

Possible later tools include selecting/saving a dedicated AI profile or changing machine settings. Starting/stopping
brew, steam, flush, grind, OTA, or autotune is not implied by this quest. Any such stage needs its own design,
authentication/authorization decision, confirmation model, strict limits, T-card, and bench plan.

## 5. Risks and limits

- **Machine safety:** stage 1 is read-only. Do not call `activate`, `deactivate`, `setMode`, temperature setters,
  autotune, OTA, or console functions. Never weaken the controller fail-safe, thermal runaway, link-loss stop, or
  watchdogs.
- **Network security:** validate `Origin` as the transport specification requires; reject an invalid origin with 403.
  Do not add permissive CORS headers. Stage 1 is LAN-only, read-only, and has no Internet exposure or port forwarding.
  It is not an Internet-safe authenticated service.
- **Memory/network stability:** cap bodies before buffering, avoid duplicate responses from request/body callbacks,
  use PSRAM-backed JSON where appropriate, bound lists and strings, and avoid long-lived streams. Refuse storage-backed
  calls during OTA. Check behavior under normal web UI traffic, not only with one curl request.
- **Concurrency:** HTTP handlers execute in AsyncTCP context. Reuse established read paths, respect Controller/process
  locking rules, and do not create blocking work or unbounded tasks.
- **Compatibility:** implement one pinned protocol revision correctly. Do not copy old tutorials that use `initialize`,
  `ping`, `Mcp-Session-Id`, or GET/SSE without checking their revision.

## 6. Open questions

1. Which MCP client will the owner use daily? This does not block stage 1; verify with current MCP Inspector first.
   Its supported protocol revisions determine whether a later dual-era compatibility card is needed.
2. Is LAN-only, read-only access without user authentication acceptable outside the initial bench? Resolve before
   exposing the endpoint more widely or adding mutating tools.

## 7. Log

- 2026-12-07: owner requested direct-on-ESP MCP implementation. Researched the current MCP transport, local firmware
  integration points, and existing external community servers. Wrote stage 1 as T-29. No code, build, or hardware
  changes yet.
- 2026-12-07: implemented stage 1 behind `GM_MCP_SERVER`: the three protocol methods, four read-only tools, bounded
  PSRAM-backed HTTP handling, Origin checks, simulator shim support, 21 focused host tests, and `docs/mcp-api.md`.
  The full native run passes 234 tests. `display-sim` cannot build on this Windows host because `sdl2-config` is
  absent, and WSL is not installed. No MCP client or hardware run has occurred; T-29 remains open for that gate.
  Firmware and clean-stock build results are in LEDGER L-169.
- 2026-12-08: after T-30 landed in the same checkout, reran the combined native suite: 19 suites, 264 test cases, all
  passed. Final firmware builds and clean-stock application-image comparisons are recorded in L-169. At the owner's request, moved
  all uncommitted MCP work from the main checkout to `.worktrees/sq-04-native-mcp` on branch `sq-04-native-mcp`; the
  main checkout was left clean. This does not change the remaining stage 2 client/on-module gate.
- 2026-12-08: an adversarial review (`HANDOVER-MCP-ADVERSARIAL-REVIEW.md`) found that spec-compliant clients never
  reached `/mcp`: their `Accept: application/json, text/event-stream` makes ESPAsyncWebServer 3.12.0 treat the request
  as SSE, so the `server->on()` route refused it and the web UI answered with `index.html`. The owner approved fixing
  findings 1-4: a custom `AsyncWebHandler` for `/mcp` on the module, the recent-shot entries moved off the AsyncTCP stack
  (`ToolCatalog::call` 2,800 B to 160 B), a `-32022` answer to `initialize`, and error responses without an unreadable
  `id`. Focused suite 26/26, native run 19 suites / 269 cases; `display-headless-n16r8`, `controller-stm32-blackpill`
  and stock `controller` build. Still uncommitted and not flashed. Stage 2 starts with the `curl` check with and
  without that `Accept` header; the other Low findings are documented limitations in T-29.
- 2026-12-09: shelved by the owner. Everything that was uncommitted in this worktree is committed on this branch as it
  stood (review fixes 1-4 applied, never flashed, no MCP client run). The handover for picking it up again is
  `docs/fork/side-quests/SQ-04/HANDOVER.md` on `master`. The IDs T-29, L-169 and R-24 used in this branch were
  taken by other work on `master` while this branch sat; the handover says how to renumber them.
