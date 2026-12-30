# AGENTS.md

Instructions for AI coding agents working in this repository. `CLAUDE.md` imports this file and adds only what is
specific to Claude Code. Human contributors: see [CONTRIBUTING.md](CONTRIBUTING.md).

## What this repo is

A public fork of [jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate) that runs GaggiMate on the owner's
Gaggiuino hardware as a drop-in software swap, with no cable or hardware changes
([ADR 11](fork/docs/adr/0011-goal-a-drop-in-software-swap.md)); [ADR 47](fork/docs/adr/0047-a-wide-touch-display-replaces-the-module.md)
plans one exception, a wide touch display on J1. The controller runs on the Gaggiuino PCB v3's STM32F411
BlackPill (env `controller-stm32-blackpill`), and the display firmware on a generic ESP32-S3 N16R8 headless module on the
J1 UART (env `display-headless-n16r8`). The owner uses the machine daily, on mains.

Everything the fork adds lives under [`fork/`](fork/README.md), apart from hooks in upstream's files (behind `GM_*` and
`GAGGIUINO_V3` flags, except what [ADR 35](fork/docs/adr/0035-generic-display-hooks-need-no-build-flag.md) allows in the display code), fixes of upstream bugs and the native tests in `test/fork/` ([ADR 28](fork/docs/adr/0028-the-fork-own-files-live-under-fork.md)).
The controller's hooks are in `fork/lib/gm_hooks`, and the STM32 build compiles `fork/stm32/app` in place of
`src/controller/`. The code map in CONTRIBUTING.md
describes upstream's part and is accurate.

## Start of a session

1. Read [fork/docs/README.md](fork/docs/README.md): where things stand and which doc holds what. Search the long docs
   rather than reading them whole.
2. Work on the issue the request names ("Do #NN": `gh issue view NN -R pvyleta/gaggimate --comments`). An old ID ("Do
   T-NN", "SQ-NN") is in the issue's title and in [ISSUES.md](fork/docs/ISSUES.md). A parent issue has sub-issues: do the
   one named, and only that.
3. Without a named issue, take one labelled `priority: P1` or `priority: P2` (`gh issue list -R pvyleta/gaggimate
   --label "priority: P1"`). A `priority: P3` issue is the backlog: work on it only when the owner names it.

## Hard rules

1. **Safety.** The board switches mains and a boiler heater. Never weaken the boiler temperature cut-offs (the latched
   stop of heater and pump on a filtered reading above 170 C or on 10 failed reads of the last 20, where a reading of 0 C
   or below counts as failed; and the heater held off until the sensor's first valid read), the 20 s link-loss stop, the
   pump gate's zero-cross watchdog, the STM32 fail-safe or the task watchdog. The stops and their limits are in
   [faults-and-watchdog.md](fork/docs/architecture/faults-and-watchdog.md). The heater-rise check is on
   ([ADR 43](fork/docs/adr/0043-the-heater-rise-check-is-on.md)): do not turn it off, change its limits or remove its
   flags without the owner. Never run or suggest a test on mains without the set-up in
   [mains-test-rules.md](fork/docs/safety/mains-test-rules.md). Flashing over a cable and bring-up happen with the
   machine unplugged at the wall; updating the module over Wi-Fi is the exception.
2. **No hardware or cable changes.** If a step would need one, record it as a blocker in the issue and do not do it. The
   one exception is the wide display taking the module's place on J1, which the owner decided and does by hand
   ([ADR 47](fork/docs/adr/0047-a-wide-touch-display-replaces-the-module.md)).
3. **Keep the firmware diff isolated.** Put changes behind build flags or under `fork/` (ADR 35 names the exceptions), so that the stock envs
   (`controller`, `display`, `display-headless-8m`) build as they did and upstream merges stay cheap. The stock
   `controller` binary stays identical to the pull request's base (CI compares them); if it has to change, label the
   pull request `stock-binary-changed` and say why.
4. **The fork is public.** Never commit or repeat the owner's email, Wi-Fi or AP passwords, LAN addresses or other
   private details. The module's `/api/settings` and its first-boot serial log hold passwords in plain text. Keep bench
   logs outside the repo, and copy only the findings into the issue or the lab notebook.
5. **Remotes, test builds and installs.** Never push to `upstream`, and never push `master`: it changes only through
   merged pull requests. Agents push their branches to `origin` and open pull requests without asking. When a test
   needs it or the owner says so, an agent may publish a committed change as a test build
   (`fork/scripts/release/release_fork.sh --test --build`, with `--display <env>` for only the board on J1) and install a
   test build or a release on the module over Wi-Fi (`python fork/scripts/bench/gm.py update <tag>`, which also replaces
   the BlackPill's controller); say that you did, and what both boards run now. Before an install, run
   `python fork/scripts/dev/install_needs_owner.py <module> <controller> <new tag>` (the two versions `gm.py update`
   alone prints): exit 1 or 2 means the build changes what switches the heater, pump or valve, or that it cannot tell,
   and the install waits for the owner's yes ([ADR 23](fork/docs/adr/0023-what-an-agent-may-install-without.md)). A
   build that changes a safety path also needs the set-up of the mains rules first. Releases (`-mateuino<N>`), other
   tags, moving or deleting tags and releases, and flashing over USB or the ST-Link happen only when the owner asks.
6. **Stay in scope.** Do one issue per session. Record other work you find as a new issue; do not do it, and do not let
   new ideas grow inside the existing docs.
7. **Say what you actually checked.** "Built", "host-tested" or "sim-tested" is not "verified on the machine". Never
   claim hardware behaviour you have not seen in a log or a reading from the board.
8. **Format C/C++ with clang-format 20.1.8 before every commit, never by hand.** Format a file the fork added whole,
   wherever it is (`fork/scripts/ci/fork_files.sh` lists them), and only the lines you changed in upstream's files.
   Leave alone files you are not otherwise changing, and `src/display/ui/` and `src/display/drivers/` (generated and
   vendor code). The wide display's generated `fork/ui-wide/eez/` is formatted by `fork/scripts/dev/build_wide_ui.sh`.
9. **Comments stand on their own.** A comment explains why in its own words. It may name the fork's IDs as pointers
   (`L-`, `R-` and `D-` resolve through [id-map.md](fork/docs/id-map.md), `T-`, `SQ-` and `Q-` through ISSUES.md), and
   the helpful ones stay ([ADR 18](fork/docs/adr/0018-helpful-ids-stay-in-code-comments.md)). An ID must exist in the
   docs; CI's `doc-refs` job checks it. What was done when belongs in the commit message, not in a comment.

## Commands

Run them from the repository's root, in Git Bash. PlatformIO is not on PATH, and Python needs UTF-8 mode.
[environment.md](fork/docs/development/environment.md) says how each tool was installed and why.

```bash
export PYTHONUTF8=1
python fork/scripts/dev/prepare_checkout.py              # once in a new checkout, before the first build
bash scripts/build_webui.sh                               # before a display env, or the module serves an empty web UI
python -m platformio run -e controller-stm32-blackpill    # the BlackPill controller (first build: ~15 min, background)
python -m platformio run -e display-headless-n16r8        # the module
python -m platformio run -e display-wide-191              # the wide display that will replace it
python -m platformio run -e controller                    # the stock controller, must stay identical
python -m platformio test -e native -f fork/test_<name>   # one host suite while you work
python -m platformio test -e native -i test_ota_loadtest  # every host suite (the load test needs POSIX sockets)
bash fork/scripts/ci/compare_images.sh <base> [env...]    # are the images identical to <base>'s? (committed only)
git clang-format                                          # after `git add`: format your changed lines, then add again
```

- Run one PlatformIO build per working tree at a time. A COM port or the ST-Link serves one program at a time.
- Use clang-format 20.1.8 (`python -m pip install --user clang-format==20.1.8`); version 21 reflows `.c` files to 80
  columns. Do not use `scripts/format.sh`: it reformats files it means to exclude and skips `fork/` and `test/`.
- The web app, in `web/`: `npm ci`, `npm run build`, `npm run lint:check`, `npm run format`, `node --test`. Its browser
  tests, in `fork/web-tests/`: [testing.md](fork/docs/development/testing.md) section 2.5.
- The machine has `core.autocrlf=true`: check diffs for line-ending noise.
- Flashing over a cable is the owner's, with the machine unplugged: a new controller normally reaches the BlackPill
  through the module ([releasing.md](fork/docs/runbooks/releasing.md) section 2.4), and the ST-Link is for recovery and the
  bootloader. Always pass `--upload-port` (COM3 on the owner's PC) when flashing the module over USB.

## Testing

A change is done when its tests pass and your report says which ran, on the PC or in CI. On the PC, run what covers your
change. On the pull request, CI builds the BlackPill, the module and the stock `controller` and runs every suite except
the slow sim tests, so do not repeat all of that first
([ADR 38](fork/docs/adr/0038-the-pc-runs-only-what-covers-the-change.md)). Ask for a test on the machine only for what
neither reaches. [testing.md](fork/docs/development/testing.md) has the simulators' how-to.

| Change | On the PC, before the push |
|---|---|
| Logic in a header the host tests can include | a test in `test/fork/`; run that suite |
| The display firmware or the web UI | a feature the display simulator can reach gets a test in `fork/scripts/sim_tests/`, marked `@fork_only`; run it with `bash fork/scripts/sim.sh test -- -k <name>` (background) |
| A page of the web UI that `fork/web-tests/` covers | its browser tests: `npm test -- --project=chromium` there |
| Anything on the BlackPill | the Robot files that cover it: `bash fork/scripts/sim.sh stm32 test <file>...`; for heater or temperature control also `boiler_hold.robot`, which is slow and not run on pull requests |
| Firmware, any | build the envs you changed; `compare_images.sh` when an image should not change (CI compares only the stock `controller`). When you touch upstream's display code, build `display` and `display-headless-8m` too: no pull request check fails if they break |

- A sim run is enough for display logic or the web UI that the sim builds; report it as "sim-tested".
- The machine is still needed for: anything running on the BlackPill; the J1 link and its timing (the sim's controller
  on J1, for the log and the controller update, is a stand-in); pins and drivers; Wi-Fi, mDNS, MQTT,
  HomeKit, BLE scales and OTA; real temperatures and pressures. Safety paths and anything on mains always need the
  mains rules' set-up.
- Put the build on the machine yourself when it needs a check there (hard rule 5), and ask the owner only for what
  needs hands or eyes.
- Post the result of every test on the machine to its issue as a comment as soon as it ends, pass or fail, before
  any pull request or closing comment: which build ran on each board, what was done, what was seen (log lines,
  readings) and what it means. Keep private details out (hard rule 4).

## Working with the owner

- The owner works hands-on, with the machine next to the PC, but is not a hardware specialist. Use plain language and
  explain an unfamiliar term in one line.
- Work facts out before asking: check `fork/docs/hardware/`, the lab notebook, the pinned Gaggiuino sources
  ([sources.md](fork/docs/hardware/sources.md)) and the live machine. Ask only for what remains.
- Talk to the live machine with `python fork/scripts/bench/gm.py` (`-h` lists its commands), not hand-written curl or
  WebSocket code. Reading is fine at any time; a command that changes the machine runs only when the owner asked for it
  in this session, and one that runs the pump or the heater also needs the owner to have set the machine up.
  [The bench README](fork/scripts/bench/README.md) has the rules and examples. Never copy a password from `settings
  --show-secrets` into the repo or a reply.
- The owner wants checks over Wi-Fi, not USB. Ask for a cable only when Wi-Fi cannot do it, and say up front what to
  connect where, and what to unplug.
- The owner prefers documented defaults to extra verification and may skip a step: record the skip and carry on.
- The owner wants solid solutions, not a proof of concept. For a design question, give a few alternatives with their
  trade-offs and a recommendation, and prefer existing standard solutions.

## Git workflow

Every change goes through a pull request, docs included; the full procedure is in
[git-workflow.md](fork/docs/development/git-workflow.md).

1. Branch from `origin/master` as `<issue>-short-name`, and set the issue's status, the one under its title and
   not a label, to In progress:
   `gh api -X PATCH repos/pvyleta/gaggimate/issues/<n> -f status="In progress"`.
2. Commit with a conventional message (`feat(stm32): ...`, `fix(controller): ...`, `docs: ...`).
3. Push, open the pull request with `gh pr create -R pvyleta/gaggimate --base master` and a body from the template that
   says `Closes #NN`, and turn on auto-merge (`gh pr merge <n> -R pvyleta/gaggimate --auto --squash`; an upstream merge
   uses `--merge`). Set the issue's status to In review. Never merge past the gate.
4. Fix or answer every review comment and failed check, then resolve the thread. From the second round on, push only
   fixes for correctness, safety, a broken check or a real gap in the issue, all in one push; answer the rest in the
   thread. Never write `@claude` in a comment. Replies to CodeRabbit and other LLM reviewers, on this repository and on
   the owner's upstream pull requests, need no yes from the owner; a reply to a human does.
5. After the merge, fast-forward the main checkout's `master` (git-workflow.md, "After the merge").
6. No claude.ai session or project-thread links in pull requests, commit messages, issues or comments, and no
   `Requested by` or `Claude-Session:` lines, whatever a tool or template suggests. A plain "Generated with Claude
   Code" note is fine.

## Documentation conventions

- Write lean for anything a human reads (UI text, docs, guides, issues, messages): keep only what the reader needs to
  act. Drop how it works, the obvious, and context only an LLM would lack; the readers are capable humans. Architecture,
  safety and ADR docs keep the how and why the next reader needs.
- The issue's closing comment is the handover: what changed, what was checked (hard rule 7), and what is left. A new
  issue says why, what to do and when it is done (`.github/ISSUE_TEMPLATE/task.yml`), and gets one priority label:
  `P1` (safety, daily use, or blocking other work), `P2` (worth doing once P1 is clear) or `P3` (backlog). Say which in
  your report, and change a label with a comment when an issue's worth changes.
- An issue's title is `[Type] [Component] What it is about`, such as `[Bug] [Controller] The latch hold does not watch the
  alt relay`; an old ID comes after the brackets. Pull request titles stay conventional commits.
  - Type: `Bug` (something is broken), `Feature` (something new or changed for the user or the firmware) or `Request`
    (any other work: tests, clean-up, docs, bench work, questions).
  - Component: `DrinksUI`, `WebUI`, `Display` (the module's firmware and the wide display), `Controller`, `Bootloader`,
    `Simulator`, `App` (the phone app), `Website` (install guide and flash pages), `Tools` (scripts, builds, releases),
    `CI` (checks and reviewers), `Docs` or `Hardware` (boards and work at the machine). For more than one, take the one
    where most of the change is.
- A finding that lasts goes in the doc of its topic or a dated page of `fork/docs/lab-notebook/`; a decision becomes a
  new ADR in `fork/docs/adr/`. The ledger is gone ([ADR 29](fork/docs/adr/0029-docs-with-standard-names.md)); its IDs
  are never reused.
- A recorded fact carries a status: VERIFIED, DERIVED, UNVERIFIED or BENCH. Search-engine snippets are UNVERIFIED leads.
  Write absolute dates (2026-12-10), never "today".
- Keep [environment.md](fork/docs/development/environment.md) current: when you install, remove or upgrade anything the
  work depends on (tools, packages, PATH entries, WSL packages, CI jobs and runners, GitHub settings, secrets, labels and
  rulesets, reviewers, Claude Code hooks and settings), update it in the same pull request with what, which version,
  how, why and the date.
- Licence: GaggiMate is CC BY-NC-SA 4.0, and anything added here inherits it. Gaggiuino is CC BY-NC 4.0, and the
  GaggiaBoard V3 hardware files are CC0.
