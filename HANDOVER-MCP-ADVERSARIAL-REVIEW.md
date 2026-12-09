# HANDOVER: Adversarial review of native MCP (T-29 / SQ-04)

Created 2026-12-08 at the owner's request. This is the next task, before SQ-04 stage 2 flashing.

## 1. Mission

Independently try to break the native MCP implementation and falsify its safety, correctness, and compatibility claims.
This is an **adversarial code review, not a rubber stamp and not a fix implementation task**.

Deliver findings ordered by severity, with file/line references and concrete evidence. Separate confirmed defects from
hypotheses and unverified on-device risks. Also identify important requirements or attack surfaces that the current tests
do not exercise. A result of "no findings" is acceptable only after the review below has actually been performed.

## 2. Working location and boundaries

- Worktree: `C:/Users/petrv/pvyleta/gaggimate/.worktrees/sq-04-native-mcp`
- Branch: `sq-04-native-mcp`
- Base commit: `6d902923cb30b808336de5ae96c94148b3f0391f` (`6d90292`)
- All MCP implementation, tests, and documentation are **uncommitted**. Do not use the clean main checkout as the
  implementation under review.
- Read `AGENTS.md`, `HANDOVER.md`, `TASKS.md` T-29, `side-quests/SQ-04-native-mcp-server.md`, `docs/mcp-api.md`, and
  LEDGER L-169/R-24 before reviewing code.
- **Review only by default:** do not edit the implementation, tests, generated assets, or task records. Do not commit,
  push, flash, install system dependencies, or perform mains/hardware work. Temporary repro harnesses belong outside the
  repository and must be cleaned up. If a defect needs a fix, report it and let the owner decide the follow-up.
- Running existing host tests and read-only inspection commands is allowed. Run only one PlatformIO process per tree.
- Do not expose private settings, credentials, Wi-Fi details, or LAN addresses in the report. `gaggimate.local` is the
  already-documented example hostname.

## 3. Implementation map

| Area | Files |
|---|---|
| HTTP route, request/body lifecycle, response lifetime, Origin checks, real data sources | `src/display/plugins/mcp/McpPlugin.cpp`, `McpPlugin.h` |
| JSON-RPC/MCP validation and response construction | `src/display/plugins/mcp/McpProtocol.h` |
| Tool definitions, schemas, arguments, sorting, output conversion | `src/display/plugins/mcp/McpTools.h` |
| Plugin registration and stock line-number preservation | `src/display/core/Controller.cpp` |
| Build flags and native-test dependency | `platformio.ini` |
| Desktop web-server shim changes | `sim/web/ESPAsyncWebServer.h`, `.cpp` |
| Existing focused tests | `test/test_mcp_protocol/test_mcp_protocol.cpp` |
| Intended public contract | `docs/mcp-api.md` |
| Official protocol references and staged scope | `side-quests/SQ-04-native-mcp-server.md` |

Also inspect the real APIs behind the adapters rather than assuming the test fake represents them:
`Controller.h`, `ProfileManager.h/.cpp`, `ShotHistoryPlugin.h`, `shot_log_format.h`, `PsramAllocator.h`,
`PsramStlAllocator.h`, `WebUIPlugin::setupServer/start`, the `webui:server:register` event, and the AsyncTCP flags in
`platformio.ini`.

## 4. Intended contract to challenge

- `GM_MCP_SERVER` is enabled only for `display-headless-n16r8` and `display-sim`.
- Only `POST /mcp`, MCP `2026-07-28`, `server/discover`, `tools/list`, and `tools/call` are supported.
- Responses are immediate `application/json`; there are deliberately no sessions, SSE, GET streams, `initialize`,
  `ping`, resources, prompts, or subscriptions.
- Exactly four read-only tools exist: `get_machine_status`, `list_profiles`, `get_profile`, and `list_recent_shots`.
- Request cap 16 KB, response cap 64 KB, structured tool output cap 24 KB. Recent-shot default/max is 8/20. Profile IDs
  are documented as 1-64 ASCII letters, digits, underscores, or hyphens.
- No machine control, settings, credentials, arbitrary files, console, OTA operation, or profile writes may be exposed.
- Storage-backed reads refuse during OTA. Origin validation occurs without permissive CORS. Absent Origin is accepted for
  native clients; unauthenticated LAN read access is an accepted stage-1 boundary recorded in R-24, not automatically a
  new finding.

Check these claims against the official `2026-07-28` lifecycle, Streamable HTTP, and tools specifications linked from
SQ-04. Do not substitute rules from older initialization-based MCP tutorials.

## 5. Adversarial review priorities

### A. Protocol and HTTP conformance

- Validate required metadata, headers, `resultType`, discovery/tool-list cache metadata, error codes, HTTP statuses, and
  header/body agreement directly against the pinned specification.
- Try null, missing, boolean, fractional, very large, and duplicate JSON fields; notifications; batches; unknown methods;
  unsupported versions; missing/extra params; cursor handling; and wrong `Mcp-Name`.
- Check method/version validation precedence and whether malformed requests receive the specified JSON-RPC and HTTP
  response, not merely a plausible error.
- Check `Content-Type` case and parameters, `Accept`, content length versus actual chunks, empty bodies, GET/DELETE/
  OPTIONS, and responses to invalid Origin. Determine whether the implementation is stricter or looser than the spec in a
  way that breaks real clients.
- Inspect every success and error result for valid JSON-RPC ID propagation and valid MCP tool-result shape.

### B. AsyncWebServer/AsyncTCP lifetime and exactly-once behavior

- Trace request-handler/body-callback ordering for body-before-handler, handler-before-body, chunked bodies, zero-length
  bodies, early errors, oversize bodies, invalid chunk indices, disconnects, and normal completion.
- Audit `_tempObject` ownership, `onDisconnect`, `deleteState`, early returns, allocation failures, and response fillers
  for leaks, double deletion, stale captures, use-after-free, duplicate responses, or no response.
- Verify that the lambdas' captured `String`, `std::shared_ptr<Text>`, and message pointers remain valid until the real
  asynchronous response filler is finished. Simulator behavior is not proof of AsyncTCP behavior.
- Check interaction with other web routes and normal WebSocket traffic conceptually; identify what requires an on-device
  soak rather than claiming it is safe by inspection.

### C. Memory, bounds, and failure paths

- Check where each 16/24/64 KB limit is enforced and what can allocate before the check. Include ArduinoJson documents,
  duplicate JSON text copies, `std::string`/PSRAM strings, `std::function`, vectors, and response serialization.
- Look for allocation/overflow paths that abort, throw, truncate, return a partial success, or exceed the cap before
  converting to an error. Check `JsonDocument::overflowed()` coverage on both request and response paths.
- `list_profiles` loads and stores every listed profile before serialization: assess whether output is genuinely bounded
  under corrupted or unusually large profile storage.
- Measure or derive the AsyncTCP stack cost, especially `ShotIndexEntry entries[20]`, profile objects, schema generation,
  and serialization. The configured AsyncTCP stack is 8192 bytes.
- Test integer conversion boundaries, including values outside the C++ `int` range; do not assume JSON-schema bounds and
  the manual argument checks behave identically.

### D. Data correctness, schemas, and concurrency

- Compare tool output and output schemas with the actual `writeProfile`, machine-status getters, and `ShotIndexEntry`
  fields. Look for missing required fields, incorrect units, signedness, null/NaN behavior, ordering, deleted-shot
  filtering, and profile identity mismatches.
- Verify that `get_profile` accepts exactly the documented ASCII ID alphabet and that integer `limit` validation cannot
  be bypassed by overflow/truncation or ArduinoJson numeric typing.
- Check whether AsyncTCP-context calls into Controller, ProfileManager, and ShotHistoryPlugin require locking or can race
  normal display/web activity or OTA. Confirm the real selected-profile and filesystem access patterns.
- Check failure atomicity: a partially written output document, one unreadable profile, or a storage error must not be
  reported as complete valid data.

### E. Security boundary

- Attack `originMatchesHost` with mixed case, explicit/invalid ports, trailing dots, paths, queries, userinfo, multiple
  headers, malformed authorities, IP forms, and simulator-only origins. Check for out-of-bounds reads as well as bypasses.
- Confirm no existing settings/log/profile API is accidentally exposed beyond the four intended operations and that tool
  output cannot disclose credentials through reused generic writers.
- Assess denial-of-service potential within the accepted LAN threat model: repeated requests, concurrent requests,
  disconnect storms, large valid JSON, and normal web UI traffic. Distinguish proven defects from stage-2 measurements.

### F. Isolation and simulator fidelity

- Confirm stock builds contain no MCP code or route and that native-only ArduinoJson changes do not alter firmware envs.
- The two `#line` directives in display `Controller.cpp` are intentional: without them, guarded additions shift stock
  logging's `__LINE__` machine-code constants. Do not remove them as stylistic noise. Assess their maintainability and
  correctness after upstream changes.
- Compare the simulator shim with the subset of ESPAsyncWebServer behavior used by MCP. Look for header aliasing,
  disconnect/destructor differences, content length/chunk semantics, response-filler differences, and CORS behavior that
  could hide device bugs or regress existing routes.
- Treat `display-sim` as unavailable on this Windows host unless the environment has changed: `sdl2-config` is missing
  and WSL is absent. Do not install dependencies or rewrite the simulator for this review.

### G. Test-suite adequacy

- Map every T-29 verification requirement to an actual test. The 21 passing tests primarily exercise protocol/tool helper
  headers with a fake source; they are not end-to-end HTTP tests.
- Specifically look for gaps in malformed JSON through the real HTTP path, chunking, request oversize, disconnects,
  exactly-once responses, allocation failures, real storage failures, schema validation, non-ASCII IDs, extreme integer
  values, and concurrent requests.
- Assess whether tests assert only implementation conventions or the actual pinned MCP specification. Identify mocks that
  can hide real API behavior.

## 6. Evidence already obtained by the implementation agent

These are inputs to review, not conclusions to repeat without checking:

- Focused MCP suite: 21/21 passed.
- Combined native run, excluding POSIX-only `test_ota_loadtest`: 19 suites, 264 test cases, 264 succeeded, 0 failed.
- All five required firmware environments built successfully. Sizes and stamps are in `HANDOVER.md` and L-169.
- Against clean archives of the **actual base `6d90292`**, all three stock application images had zero differences outside
  the ELF SHA-256 field and image checksum/hash trailer. Raw `.bin` files are not byte-identical because build-path-
  dependent ELF debug metadata is hashed into the image. Do not resurrect the rejected pre-T-30 `ccd6a19` baseline.
- No real HTTP request, MCP Inspector/client call, WebSocket regression run, heap/watchdog soak, or on-module MCP test has
  occurred. No MCP firmware has been flashed.
- `clang-format` was unavailable. `git diff --check` was clean.

Useful baseline commands on Windows:

```bash
cd C:/Users/petrv/pvyleta/gaggimate/.worktrees/sq-04-native-mcp
git status --short
git diff --check
PYTHONUTF8=1 python -m platformio test -e native -f test_mcp_protocol
PYTHONUTF8=1 python -m platformio test -e native -i test_ota_loadtest
```

Do not start a long all-environment rebuild unless the review needs it; no implementation changes are authorized here.

## 7. Required report format

For each finding:

1. **Severity and title** (Critical/High/Medium/Low), with **CONFIRMED**, **DERIVED**, or **UNVERIFIED** status.
2. Exact `path:line` references and the affected tool/request path.
3. Attacker/client/input preconditions and a minimal reproduction or derivation.
4. Expected behavior versus actual behavior, citing the relevant spec or project requirement.
5. Impact, smallest defensible fix direction, and the missing regression test.

End with:

- Areas reviewed and commands actually run, with results.
- Open on-device questions that static/host review cannot settle.
- An explicit verdict on whether SQ-04 stage 2 should proceed unchanged, proceed with documented limitations, or wait for
  fixes. Do not mark T-29 done and do not claim hardware verification.

## 8. Result (2026-12-08)

The review ran on 2026-12-08 in a separate session. It found one blocking defect (finding 1: spec-compliant clients
never reached `/mcp`, because their `Accept: text/event-stream` makes ESPAsyncWebServer route the request to the web
UI's catch-all) and three cheap protocol fixes (2: a 2.8 KB stack frame on the AsyncTCP stack; 3: an unhelpful error
for `initialize`; 4: `"id": null` in error responses). The owner approved fixing exactly findings 1-4, and a follow-up
session fixed them on 2026-12-08, still uncommitted on this branch. Findings 5-9 stay open as documented limitations.
Details, tests, builds and the open items are in TASKS T-29 ("Review (2026-12-08)"). Finding 1 has no host test; the
`curl` check at the start of SQ-04 stage 2 is its regression test.
