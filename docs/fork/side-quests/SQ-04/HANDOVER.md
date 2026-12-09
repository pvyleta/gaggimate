# SQ-04 handover: native MCP server on the module (parked)

Written 2026-12-09, when the owner parked the side quest and the sessions that worked on it were archived. Everything a
cold start needs is here or in the files this page names. The quest's card is
[SQ-04](../SQ-04-native-mcp-server.md) and its implementation card is [T-29](../../tasks/T-29.md).

## 1. Where things stand

| | |
|---|---|
| Status | **Parked by the owner (2026-12-09).** Stage 1 is written, host-tested and built. Nothing has run on the module or against an MCP client. |
| Code | Branch `sq-04-native-mcp` on `origin`, commit `0cc6cd2`. No pull request, and none is wanted until the owner takes it up again. |
| Based on | `6d90292` (2026-12-07). `master` is 100 or more commits ahead of that: the docs moved to `docs/fork/`, the ledger and the cards became one file per entry, and the simulator and CI changed. |
| Worktree | None. `.worktrees/sq-04-native-mcp` was removed on 2026-12-09 after its uncommitted work was committed to the branch. |
| What it is | A plugin behind `GM_MCP_SERVER` (on in `display-headless-n16r8` and `display-sim`) that answers `POST /mcp` with MCP protocol revision `2026-07-28`: `server/discover`, `tools/list`, `tools/call`. Four read-only tools: `get_machine_status`, `list_profiles`, `get_profile`, `list_recent_shots`. No sessions, SSE, `initialize`, resources or prompts. No machine control, no settings, no credentials. |
| Touches | `display-headless-n16r8` only (plus the simulator). No controller, BlackPill or web UI change. Stock envs unchanged (the stock `controller` image was byte-identical to its baseline when measured). |

## 2. What is on the branch

| Path | What |
|---|---|
| `src/display/plugins/mcp/McpPlugin.{h,cpp}` | The route, request body handling, `Origin` check, and the adapters to `Controller`, `ProfileManager` and `ShotHistoryPlugin`. On the module `/mcp` is its own `AsyncWebHandler` (see finding 1 below). |
| `src/display/plugins/mcp/McpProtocol.h`, `McpTools.h` | JSON-RPC and MCP validation, error bodies, the four tools with their schemas. Testable without an ESP32. |
| `test/test_mcp_protocol/test_mcp_protocol.cpp` | 26 host tests. |
| `src/display/core/Controller.cpp` | Registers the plugin behind the flag: 8 added lines in two guarded blocks, each followed by a `#line` directive so the stock binary's line numbers do not move. |
| `platformio.ini` | `-DGM_MCP_SERVER` for the two envs, and ArduinoJson for the native test env. |
| `sim/web/ESPAsyncWebServer.{h,cpp}` | The simulator's web-server shim, extended just enough for POST bodies. |
| `docs/mcp-api.md` | The public contract, limits, a `curl` and a client example. |
| `side-quests/SQ-04-native-mcp-server.md`, `TASKS.md` (T-29), `HANDOVER-MCP-ADVERSARIAL-REVIEW.md` | The card, the implementation card, and the brief and result of the adversarial review. Their text for SQ-04 and T-29 is copied to `docs/fork/` on `master`; the review brief only exists on the branch. |
| `HANDOVER.md`, `LEDGER.md`, `side-quests/README.md` | Edits to the old root-level docs. Do not carry them over (section 4). |

Measured on the base (stamp `v0.0.0-g6d90292-dirty`), after the review fixes: `display-headless-n16r8` 3,118,613 B flash and
83,212 B RAM (+324 B over the build before the fixes); `controller-stm32-blackpill` 158,196 B and stock `controller`
735,153 B, both unchanged. Native tests: 19 suites, 269 cases, 0 failed. Formatted with clang-format 20.1.8.

## 3. What was found, and what is still unproven

**Adversarial review, 2026-12-08.** The owner approved fixing findings 1 to 4, which are fixed on the branch:

1. **High.** A spec-compliant client never reached `/mcp`. Its `Accept: application/json, text/event-stream` makes
   ESPAsyncWebServer 3.12.0 treat the request as SSE, `server->on()` handlers refuse that, and the web UI's catch-all
   answered with `index.html`. Fixed with a custom `AsyncWebHandler` that ignores `Accept`. **Compiles against the real
   library; no request has ever reached it.** No host test can. The `curl` check with and without that `Accept` header is
   the regression test.
2. **Medium.** `list_recent_shots` kept about 2.5 KB of shot-index entries on AsyncTCP's 8 KB stack (`ToolCatalog::call`
   frame 2,800 B). Now on the heap, PSRAM first (frame 160 B plus 144 B for `listRecentShots`, measured with
   `-fstack-usage` on the Xtensa compiler; the host variant uses `malloc`, so the module's frame may differ a little).
3. **Low.** `initialize` gets HTTP 400 with `-32022` naming `2026-07-28`.
4. **Low.** Errors whose id cannot be read omit `id` instead of sending `"id": null`.

**Left open as documented limits** (T-29, "Review"): storage errors are reported as complete data (empty profile folder,
short shot-index read, rebuild or delete-all running); one unreadable profile fails all of `list_profiles`, which also
lists file-name ids where other outputs use the JSON `id`; the `#line` lines make `Controller.cpp`'s reported line numbers
4 or 8 off and need a guard after upstream merges; `limit: 5.0` is rejected; and some nits (a base64 `Mcp-Name` is not
decoded, an embedded NUL is accepted in string arguments, Origin `http://0.0.0.0` is accepted while an interface is
down). A candidate SHELVED item with no ID: ESPAsyncWebServer runs the handler after a chunked-body framing error and the
response it then passes to `send()` leaks.

**Not verified at all:** no real HTTP request has reached the new handler; no MCP client (Inspector or other) has
discovered or called a tool; `display-sim` never built with it on the PC that wrote it (no `sdl2-config`, no WSL then);
nothing was flashed; the AsyncTCP stack high-water mark was never read (no build reports it; it needs a small diagnostic,
`uxTaskGetStackHighWaterMark` on the `async_tcp` task); free heap and watchdog behaviour under web UI traffic were not
looked at. Risk R-24 on the branch (no authentication, readable by any client on the LAN, accepted for a read-only stage 1)
is open.

## 4. Picking it up again

1. **Ask the owner first** whether the quest is wanted and which MCP client they use (card section 6, question 1): a client
   that only speaks `2025-11-25` or earlier needs a separate dual-era card. Question 2 (is unauthenticated, read-only LAN
   access acceptable) must be settled before the endpoint is exposed more widely, and before any mutating tool.
2. **Merge the branch into a fresh branch from `origin/master`.** A trial merge on 2026-12-09 (`git merge-tree`) merged the
   code files cleanly (`Controller.cpp`, `sim/web/ESPAsyncWebServer.*`, the plugin and the test) and conflicted only in:
   `HANDOVER.md`, `LEDGER.md` and `TASKS.md` (deleted on `master`), `docs/fork/side-quests/README.md`, `platformio.ini`,
   and the SQ-04 card (which `master` now has, in `docs/fork/side-quests/`). Resolve it by taking `master`'s side of every
   doc, and both sides of `platformio.ini`. `docs/mcp-api.md` and `HANDOVER-MCP-ADVERSARIAL-REVIEW.md` may stay or move
   under `docs/fork/`.
3. **Renumber the branch's IDs.** The branch's `LEDGER.md` adds an addendum to `L-169` (the MCP builds) and a risk `R-24`
   (no authentication). `master` has other entries under both IDs (L-169: the SQ-02 stage 2 build; R-24: a rocker left on
   at a controller restart). File them as `L-T29-1` and `R-T29-1` in `docs/fork/ledger/` (format in its README) and change
   the references in `docs/mcp-api.md`, the code comments and the card. `T-29` itself is free on `master`: the shelved card
   holds it.
4. **Re-check the stock binaries** (AGENTS.md hard rule 3): `python -m platformio run -e controller` must match the base
   (`scripts/ci/compare_images.sh <base-ref> controller`), and `display` and `display-headless-8m` must not compile any MCP
   code. The `#line` directives in `Controller.cpp` exist for that, and they must still land where they did after the merge.
5. **Test it on the PC before anything else.** `bash scripts/sim.sh test` and `python -m platformio test -e native -i
   test_ota_loadtest` first. Then `bash scripts/sim.sh run --headless`, `wait`, and point an MCP client at
   `http://127.0.0.1:8080/mcp`. The simulator now builds on the PC (SQ-07, `scripts/sim.sh`), which the branch's author
   could not do. Keep in mind the simulator registers `/mcp` with `server->on()`, the path finding 1 is about, so only the
   module can show the custom handler working. A black-box test in `scripts/sim_tests/` marked `@fork_only` is the usual
   way to keep a display feature the sim can reach (AGENTS.md, Testing).
6. **Stage 2 on the module** needs the owner. `src/display/core/Controller.cpp` is on the list in AGENTS.md hard rule 5 that
   makes an install wait for the owner's yes, so check the diff against the running tag as that rule says, even though the
   plugin itself switches nothing. No BlackPill or mains work is needed to prove connectivity. Start with the `curl` check
   from `docs/mcp-api.md`, with and without `Accept: application/json, text/event-stream`: both must return JSON. Then call
   all four tools with a current client, try malformed and oversized requests, log the stack high-water mark per tool, and
   confirm the web UI, WebSocket and controller link still behave. Record the results as BENCH facts and keep settings and
   addresses out of the repo.
7. Run `bash scripts/local_review.sh` before the pull request (AGENTS.md, Git workflow): the change is over 200 lines.

## 5. Sessions that held the context

The fixes of section 3 were made in the archived session "Fix MCP review findings 1-4 (SQ-04)"; its final report is the
source of that section. The implementation itself was written on 2026-12-07 and 2026-12-08 in earlier sessions in the main
checkout, which the card's log says. Their conclusions are all in the branch's docs and in this file, so there is no need
to reopen any of them.
