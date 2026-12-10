# AGENTS.md

Instructions for AI coding agents (Claude Code, Codex, Copilot, Cursor and others) working in this repository.
`CLAUDE.md` imports this file, so keep shared rules here. Human contributors: see [CONTRIBUTING.md](CONTRIBUTING.md).

## What this repo is

A public fork of [jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate). It has one goal (D-11): run
GaggiMate on the owner's existing Gaggiuino hardware as a **drop-in software swap, with no cable or hardware changes**.

| Board | Firmware | PlatformIO env |
|---|---|---|
| Gaggiuino PCB v3 with its socketed STM32F411 BlackPill | GaggiMate controller, through an STM32 port | `controller-stm32-blackpill` |
| Generic ESP32-S3 N16R8 headless module on the J1 UART | GaggiMate headless display firmware (Wi-Fi, web UI) | `display-headless-n16r8` |

Both boards run GaggiMate, and the owner uses the machine daily on mains. Most new work is maintenance, checks on the
machine and side quests.

## Read first

The fork's own docs are in `fork/docs/` (D-16). `AGENTS.md` and `CLAUDE.md` stay in the root.

1. **[fork/docs/README.md](fork/docs/README.md)**: where things stand and what is where. Start every session here.
2. What the request names: an issue, "Do #NN" (`gh issue view NN -R pvyleta/gaggimate --comments`). An old ID
   ("Do T-NN", "SQ-NN") is in the issue's title and in [ISSUES.md](fork/docs/ISSUES.md). A side quest is a parent issue
   with sub-issues: do the sub-issue or stage named, and only that.
3. Look up the rest when you need it. These files are long, so search them rather than reading them whole:
   - [architecture/](fork/docs/architecture/overview.md): the STM32 port, the update path, faults and watchdogs.
   - [mains-test-rules.md](fork/docs/safety/mains-test-rules.md): the safety rules for work on the machine.
   - [adr/](fork/docs/adr/README.md): the decisions; [id-map.md](fork/docs/id-map.md) says where an old L-, R- or D- ID
     is now.
   - [development/troubleshooting.md](fork/docs/development/troubleshooting.md): the gotchas.
   - [environment.md](fork/docs/development/environment.md): how the PC, WSL2, CI and the reviewers are set up, and why.
   - [releasing.md](fork/docs/runbooks/releasing.md), [upstream-merge.md](fork/docs/runbooks/upstream-merge.md), [fork/scripts/bench/README.md](fork/scripts/bench/README.md).

The code map in CONTRIBUTING.md describes upstream's layout and is still accurate. The fork's own code is here:

- `fork/stm32/lib/`: the STM32 port's three libraries. `compat` is the Arduino/ESP-IDF shim, `runtime` the fail-safe,
  task watchdog, fault traps, diagnostics, post-mortem, logs and slots, and `boot` the slot and update logic that the
  bootloader, the controller and the host tests share. Keep them outside `lib/`: the shim's `freertos/*.h` headers would
  shadow ESP-IDF's in every ESP32 env.
- `src/controller/main.cpp` and `src/controller/stm32_image_info.cpp`: the STM32 start-up and the slot builds' version
  stamp.
- `fork/scripts/build/stm32_sources.py` selects the sources for the STM32 build.
- `lib/GaggiMateController/src/ControllerConfig.h` (`GAGGIUINO_V3_STM32`) and `GaggiuinoV3Check.cpp` hold the board
  config and the boot-time hardware check.
- `src/display/drivers/HeadlessDriver.h` has the module's pin flags. `src/display/core/ControllerLog.cpp` serves the
  controller log over Wi-Fi.
- `test/fork/test_*`: native host tests (Unity) for the port's logic headers.
- `fork/scripts/bench/`: `gm.py` (the live machine over Wi-Fi), log readers and other bench tools.
- `fork/scripts/dev/prepare_checkout.py`: creates a new checkout's generated source files before its first build (Commands).
- `.github/workflows/fork-ci.yml` and `fork/scripts/ci/`: the fork's CI. `ci-gate` is the job that sums it up.
- The reviewers and the merge gate: `.github/workflows/claude-review.yml` with `.github/claude-review/` and
  `fork/scripts/ci/claude_review.py` (the required Claude review), `sonar-project.properties`, `.github/workflows/claude.yml`
  (the Claude Action, on the owner's `@claude` only), and `fork/scripts/dev/sync_master.sh` (Git workflow).

## Hard rules

1. **Safety.** The board switches mains and a boiler heater. Never weaken the boiler temperature cut-offs (a reading
   above 170 C; a sensor that reads 0 C or below or fails half its reads), the 20 s link-loss stop, the pump gate's
   zero-cross watchdog (T-71), the STM32 fail-safe or the task watchdog. The BlackPill's heater-rise check (T-77: a heater
   at 90 % or more whose boiler reading does not rise) is built but off, shelved by the owner on 2026-12-09 (D-T95-1): do
   not turn it on or remove its flag without the owner. The code calls the two temperature cut-offs "thermal runaway";
   none of them sees a sensor that still reads part of the heat. Never run or suggest a live-mains test without the setup in mains-test-rules.md section 3.
   Flashing over a cable and bring-up happen with the machine unplugged at the wall; updating the module over Wi-Fi is
   the exception (mains-test-rules.md section 3 rule 4).
2. **No hardware or cable changes.** If a step would need one, record it as a blocker in the issue and do not do it.
3. **Keep the firmware diff isolated.** Put changes behind build flags (`GM_*`, `GAGGIUINO_V3_STM32`) or in
   `fork/stm32/lib/`, so that the stock envs (`controller`, `display`, `display-headless-8m`) build as they did and upstream
   merges stay cheap. **The stock `controller` binary stays identical to the pull request's base** (CI compares them).
   If it has to change, label the pull request `stock-binary-changed` and say why in its description.
4. **The fork is public.** Never commit or repeat the owner's email, Wi-Fi or AP passwords, LAN addresses or other
   private details. The module's `/api/settings` and its first-boot serial log contain passwords in plain text. Keep
   bench logs outside the repo and copy only the findings into the issue or the lab notebook.
5. **Git remotes, test builds and updates.** Never push to `upstream`. Agents push their branches to `origin` and open
   pull requests without asking (D-15). **Nobody pushes `master`**: it changes only through merged pull requests.
   Without asking, whenever a test needs it or the owner says so (D-19), agents may:
   - publish a committed change as a **test build**, the pre-release `v<upstream>-g<sha>`
     (`fork/scripts/release/release_fork.sh --test --build`, which pushes that tag), and
   - **install** a test build or a release of the fork on the module over Wi-Fi
     (`python fork/scripts/bench/gm.py update <tag>`), which also replaces the BlackPill's controller. Say that you did, and
     what both boards run now.

   **An install waits for the owner's yes when the build changes what switches the heater, pump or valve**
   (D-T80-1): the controller, the J1 link or the module's process code. Whether it does is read from the diff, not
   judged: compare the tag to install with the tag the machine runs (`gm.py update` alone shows it). Any file listed, or
   a running build whose commit cannot be fetched, means ask first:

   ```bash
   git fetch origin tag <running tag> tag <new tag>   # the clone is shallow
   git diff --stat <running tag> <new tag> -- lib/GaggiMateController lib/NanoPbComm lib/NayrodPID src/controller \
       fork/stm32 fork/scripts/build/stm32_sources.py platformio.ini fork/platformio.ini src/display/core/process \
       'src/display/core/Controller.*' 'src/display/core/ControllerSlots.*' 'src/display/core/ButtonHandler.*' \
       src/display/core/StartupModeHold.h src/display/core/SwitchResync.h src/display/plugins/BoilerFillPlugin.cpp
   ```

   A build that changes a safety path (hard rule 1) also needs the set-up of mains-test-rules.md section 3 before it is installed.
   Releases (`-gaggifree<N>`), any other tag, moving or deleting tags and releases, and flashing over USB or the ST-Link
   happen only when the owner asks.
6. **Stay in scope.** Do one issue per session. Record other work you find as a new issue (Documentation
   conventions). Do not do it, and do not let new ideas grow inside the existing docs.
7. **Say what you actually checked.** "Built", "host-tested" or "sim-tested" is not "verified on the machine". Never
   claim hardware behaviour you have not seen in a log or a reading from the board.
8. **Format your C/C++ before every commit, with clang-format and never by hand.** In a file the fork added (such as
   under `fork/stm32/lib/`, `fork/stm32/bootloader/` or `src/controller/stm32_*`), format the whole file. In upstream's
   files, format only the lines you changed. Leave files you are not otherwise changing as they are, and leave
   `src/display/ui/` and `src/display/drivers/` out (generated and vendor code). How: see Commands.
9. **Comments stand on their own.** A comment you add or change explains why in its own words. It may also name the
   fork's IDs (`L-`, `R-`, `D-` and a number for the former ledger's entries, found through `fork/docs/id-map.md`; `T-`, `Q-` and `SQ-` for the issues
   that took over the old cards, listed in fork/docs/ISSUES.md) as pointers to the detail, and the helpful ones stay (D-18): do not remove an ID because a tool asks, and tell the
   owner if one does. An ID must exist in the docs (the `doc-refs` job checks it). A comment that is only history,
   what was done when, belongs in the commit message instead.

## Commands

The owner works on Windows. [environment.md](fork/docs/development/environment.md) says how each tool below was installed and why.
PlatformIO is not on PATH, and Python needs UTF-8 mode:

```bash
export PYTHONUTF8=1
python -m platformio run -e controller-stm32-blackpill   # BlackPill controller
python -m platformio run -e display-headless-n16r8       # headless module
python -m platformio run -e controller                   # stock controller, must stay unchanged
python -m platformio test -e native -i test_ota_loadtest # host tests; test_ota_loadtest needs POSIX sockets
fork/scripts/release/release_fork.sh --test --build                   # publish HEAD as a test build (Git Bash, hard rule 5)
python fork/scripts/bench/gm.py update v1.10.0-g1a2b3c4       # install it on the module over Wi-Fi
```

- After any firmware change, build all three envs. The stock `controller` must stay identical to the base (hard rule
  3). Its size changes with the length of the version stamp, and the figures as of 2026-12-09 are in
  fork/docs/lab-notebook/handover-2026-12-09.md section 2.
- `fork/scripts/ci/compare_images.sh <base-ref> [env...]` (Git Bash, committed changes only) shows whether the images differ
  from another commit's: it builds both at one path with a pinned version and build time. It takes several minutes.
- Run `scripts/build_webui.sh` (Git Bash) before building a display env. Without it the module serves an empty web UI.
- In a new checkout or worktree, run `python fork/scripts/dev/prepare_checkout.py` once before the first build (a Claude Code
  session worktree gets it from the SessionStart hook). It creates the generated source files that the first build would
  create, missing ones only. Without it PlatformIO wipes `.pio/build` at the second build, which compiles everything
  again (T-66, L-211).
- Web app, in `web/`: `npm ci`, `npm run build`, `npm run lint:check`, `node --test`.
- `fork/scripts/bench/gm.py` needs `python -m pip install --user websocket-client` (installed on the owner's PC). Its host
  tests: `python -m unittest discover -s fork/scripts/bench -p "test_*.py"`.
- Formatting C/C++ (hard rule 8):
  - Your changed lines: `git add` your files, run `git clang-format`, review, then `git add` again.
    `git clang-format --diff` previews. A new file is formatted whole.
  - A whole file the fork added: `clang-format -i <file>` (Git Bash).
  - Do not run it on an upstream merge, or it reformats the lines upstream brought in.
  - Use clang-format **20.1.8** (`python -m pip install --user clang-format==20.1.8`). From 21 on, `.c` files miss the
    `Language: Cpp` section of `.clang-format` and are reflowed to 80 columns. VS Code's C/C++ extension bundles a newer
    one.
  - On the owner's PC, copies of `clang-format.exe` and `git-clang-format.exe` are in `~/bin`, which Git and Git Bash
    search. PowerShell has `git clang-format` but no bare `clang-format`.
  - Do not use `scripts/format.sh`, even though CONTRIBUTING.md names it. It reformats every file under `src/`, `lib/`
    and `sim/`, including the ones it means to exclude, and skips `fork/` and `test/`.
- Formatting the web app: `npm run format` in `web/`. `.editorconfig` asks for LF line endings and 4-space indents in
  C/C++. This machine has `core.autocrlf=true`, so check diffs for line-ending noise.
- Run one PlatformIO build per working tree at a time. A COM port or the ST-Link serves one program at a time, so stop
  a log reader before you flash.
- The first STM32 build downloads a toolchain and takes about 15 minutes. Run it in the background.
- Flashing, with the machine unplugged: since SQ-02 (2026-12-08) a new controller reaches the BlackPill through the module
  (fork/docs/runbooks/releasing.md section 1); the ST-Link (`-t upload`, `upload_protocol = stlink`) is for recovery and the bootloader. The
  module goes over its own USB port. The owner keeps J1 connected (four loose wires at the module), which is fine while the
  machine is unplugged at the wall; unplug the module's USB-C before mains goes back on. Always pass `--upload-port` (COM3
  on the owner's PC), or PlatformIO may pick the BlackPill's port.

## Testing

Test every new feature on the PC before you report it done. Tests on the machine are slow and need the owner, so ask
for one only for what the PC cannot reach (SQ-07).

- **Module side: the simulator.** `fork/scripts/sim.sh` runs upstream's `display-sim` (sim/README.md) in WSL2. It builds the
  real display firmware from your checkout, with a mock controller in place of the BlackPill, and serves the web UI,
  the `/api/` endpoints and `/ws` on `http://127.0.0.1:8080/`. Use 127.0.0.1, not `localhost`, which is slow from
  Windows (L-188). From Git Bash:
  - `bash fork/scripts/sim.sh run --headless` (start it in the background), then `bash fork/scripts/sim.sh wait`, then exercise
    the feature over HTTP and the WebSocket as on the live machine, or in the in-app browser. `bash fork/scripts/sim.sh stop`
    when done.
  - `bash fork/scripts/sim.sh shot <file.png>` saves the simulated touchscreen; `status`, `reset` (deletes `sim_data/`) and
    `build` also exist. Always pass `--headless` to `run`, or a window opens on the owner's screen.
  - One simulator at a time, on port 8080, so sessions take turns: `run` and `shot` build, then queue for up to 30
    minutes. **Talk to port 8080 only after `wait` has succeeded**; until then it may be another checkout's simulator.
    If `wait` fails, test nothing and read `run`'s output. A failed `wait` leaves `run` queued, and it would take the
    simulator later: `wait` again, or `stop` to cancel it. `run` refuses while this checkout's own simulator runs, and
    `wait` then succeeds on that older build: `stop` first. `status` shows who holds it and who is queued. `stop` leaves
    other checkouts' simulators alone: never use `stop --force` on another session's. A checkout with an older `sim.sh`
    neither queues nor spares others on `stop`.
  - If the sim does not build with your change, fix it inside `sim/` or behind `GAGGIMATE_SIM`, never in the stock envs.
  - `bash fork/scripts/sim.sh test` (in the background, about 3 minutes) runs the black-box tests in `fork/scripts/sim_tests/` on
    a simulator of its own with an empty state: the regression check for the display firmware, which CI also runs (job
    `sim`). `bash fork/scripts/sim.sh test --upstream` runs the same tests against upstream's firmware: a test that fails on
    the fork but passes there is a regression the fork brought in. A display feature that the sim can reach gets a test
    there, marked `@fork_only` (T-85). `gm.py --host 127.0.0.1:8080` drives the simulator like the machine.
- **Controller side: host tests.** `python -m platformio test -e native`. Logic you add to a header the tests can
  include gets a test.
- **Controller side: the BlackPill sim.** `bash fork/scripts/sim.sh stm32 test` builds the real bootloader and slot A image
  and runs the Robot tests in `fork/sim-stm32/tests/` against them in Renode (fork/sim-stm32/README.md): boot, updates over J1,
  reset flags, DMA, clocks, fault traps and the safety stops. Name a `.robot` file to run only that one, whole;
  `--jobs N` runs N files at once. Without named files it leaves out the tests tagged `slow` (the boiler's whole
  heat-up and hold, `boiler_hold.robot`), and so does CI's `stm32-sim` job, which runs the rest whenever a
  controller-side path changes, in two shards on two runners (`fork/scripts/ci/shard_robot.py`), and `ci-gate` fails with
  it. `--slow` adds them; `fork-sim-nightly.yml` runs them on master every night that the sim's sources changed, and
  before a release (fork/docs/runbooks/releasing.md). On the owner's PC `--jobs 8` runs the default set in about 6.5 minutes. Run
  the suite you touch on the PC before you push, with `--slow` when you change heater or temperature control.
- **A sim run is enough** for a change to the display firmware's logic or the web UI that the sim builds and that
  touches nothing in the next item. Report it as "sim-tested" and do not ask for a machine test.
- **The machine is still needed** for: anything running on the BlackPill; the J1 link and its timing (the sim's mock
  sits above the transport); fork features the sim does not build (`GM_REMOTE_LOG`, the controller update through the
  module); pins and drivers (`src/display/drivers/`); Wi-Fi, mDNS, MQTT, HomeKit, BLE scales and OTA; real temperatures
  and pressures (the mock is not calibrated). Safety paths (the boiler temperature cut-offs, link-loss stop, fail-safe,
  watchdogs) and anything on mains always need the bench setup in mains-test-rules.md section 3, whatever the sim shows.
- **Put the build on the machine yourself** when it needs a check there (hard rule 5), and ask the owner only for what
  needs hands or eyes at the machine.

## Working with the owner

- The owner works hands-on, with the machine next to the PC, but is not a hardware specialist. Use plain language and
  explain any unfamiliar term in one line.
- **Work facts out before asking.** Before you ask the owner to inspect hardware or settings, check the docs
  (`fork/docs/hardware/`, the lab notebook), the pinned Gaggiuino sources and docs (testing.md section 7), the owner's loader issue (L-135) and the live machine.
  Ask only for what remains.
- **Talk to the live machine with `fork/scripts/bench/gm.py`**, not with hand-written curl or WebSocket code. It reaches
  `http://gaggimate.local` (the module) over Wi-Fi and covers the status, waiting on a condition, modes, brews and
  flushes, profiles, shot history with decoded samples, settings, the controller log and console, and raw HTTP or
  WebSocket calls. `gm.py -h` lists the commands, and [fork/scripts/bench/README.md](fork/scripts/bench/README.md) has examples.
  - Reading (`status`, `watch`, `wait`, `profiles`, `shots`, `shot`, `settings`, `log`) is fine at any time.
  - Commands that change the machine (`mode`, `brew`, `flush`, `temp`, `autotune`, `set`, `profile save|select|delete`,
    `shot delete`) run only when the owner asked for them in this session. Those that run the pump or the heater also
    need the owner to have set the machine up (water, portafilter or cup, drip tray). `brew start` stops the brew
    after 120 s unless told otherwise (`--max-seconds`). That limit is gm.py's, on the PC: the module keeps a brew
    running when gm.py's connection drops, so with `--no-follow`, or if the PC sleeps or gm.py ends first, the
    profile's own end is the limit. gm.py does what the web UI does, plus installing by tag, and the firmware's
    safety stops stay in charge.
  - `update` is the exception: use it as hard rule 5 says. It refuses while a process runs, installs in Standby and
    then puts the machine back in Standby or Brew, unless someone else changed the mode meanwhile: then it leaves it
    as it is and says why (fork/scripts/bench/README.md). With no argument it only shows both boards' versions.
  - `settings` hides passwords. Use `--show-secrets` only when a task needs a password. Never copy one into the repo
    or a reply. Set one with `gm.py set wifiPassword=@<file outside the repo>`.
  - The controller log and console work only with a `GM_REMOTE_LOG` build on both boards. For a log that keeps running
    through a session, use `fork/scripts/bench/remote_log.py`.
- **Prefer wireless.** The owner wants checks done over Wi-Fi, not USB. Ask for a cable only when Wi-Fi cannot do it.
- **Every hands-on step says up front what to connect where**: which cable, which port, and what to unplug. If nothing
  needs connecting, say that.
- The owner prefers documented defaults to extra verification and may skip steps, as with the backups. Record the skip
  and carry on.
- The owner wants solid solutions, not a hacky proof of concept. For design questions, give a few alternatives with
  trade-offs and a recommendation, and prefer existing standard solutions.
- Before a session ends, leave the docs so that the next agent can start cold: the issue's closing comment, the docs of the
  topic, fork/docs/README.md, and environment.md if the setup changed (all in `fork/docs/`).

## Git workflow

`master` on the fork is the working branch (D-13), and **it changes only through pull requests** (D-15, in
force since 2026-12-08). A ruleset on it requires a pull request, the checks `ci-gate`, `claude-review`,
`SonarCloud Code Analysis` and `CodeQL`, one approving review and every conversation resolved, and refuses force pushes
and deletion. In practice the approval is the Claude review's, posted by `github-actions[bot]` (D-21; it replaced
CodeRabbit on 2026-12-09): agents open pull requests from the owner's account, and nobody can approve their own. The local `master` only ever fast-forwards to `origin/master`. Older notes that name
`stm32-blackpill-spike` mean `master`.

**At the start of a session** run `bash fork/scripts/dev/sync_master.sh` (Claude Code runs it through a hook). It fast-forwards
the main checkout and a new session worktree to `origin/master`, and warns about commits that exist only on the local
`master`. In a new session worktree it then runs `fork/scripts/dev/prepare_checkout.py` (Commands).

**Every change goes this way, docs included.** Asking the owner to commit includes all of it:

1. Work on a branch cut from `origin/master`: `<issue>-short-name` (such as `142-pump-gate`), otherwise
   `fix/...` or `docs/...`.
2. Commit. Messages are conventional: `feat(stm32): ...`, `fix(controller): ...`, `docs: ...`. The pull request's body
   names its issue with `Closes #NN` (or `Part of #NN` when the issue stays open), which links the two.
   **Review a larger change on the PC before you push it:** `bash fork/scripts/dev/local_review.sh`, once per pull request, in
   the background (it can take 15 minutes). Larger means 200 or more changed lines outside `*.md`, or any change to a
   file under a STRICT path of `.github/claude-review/rules.md`. Fix the correctness and safety findings, commit, do not
   run it again, and push. It is not a gate: if it skips or fails, say so in your report and push anyway. It runs the
   local `claude` CLI on the owner's subscription with the review's own rules, never on an API key.
3. Push the branch (`git push -u origin <branch>`) and open the pull request:
   `gh pr create -R pvyleta/gaggimate --base master --title "..." --body-file <file>`. The body follows
   `.github/pull_request_template.md`, and the title becomes the squash commit's message. One issue is one pull request.
4. Turn auto-merge on: `gh pr merge <number> -R pvyleta/gaggimate --auto --squash` (an upstream merge is the one
   exception, below). GitHub merges once everything is green. **Never merge past the gate** (`gh pr merge --admin`, or
   the owner's bypass): that is for the owner. A pull request that cannot read the repository's secrets (from Dependabot
   or another fork) gets no SonarQube Cloud result and stays blocked on purpose: the owner decides about it.
5. Fix or answer every review comment and every failed check, then resolve the thread. **So that review rounds end:**
   from the second round on, push a fix only for correctness, safety, a broken check or a real gap in what the issue asks
   for, and put all of a round's fixes into one push. Answer other points (wording, style, nitpicks) in their thread with
   a one-line reason, then resolve it without pushing, and do not reopen what is resolved. Read the review's text too:
   points outside the changed lines have no thread, and the review may approve while they stand.
   The Claude review runs on every push to a pull request that is not a draft, and approves once no finding is
   **blocking**; minor findings and nits only open threads. If you answer a blocking finding instead of fixing it (it is
   wrong, or the owner decided otherwise), reply in its thread, then re-run the review on the same commit with the
   command at the end of its text (`gh run rerun <run id> -R pvyleta/gaggimate`, the latest run only); it reads your
   reply. Each run costs the owner's Claude usage, so re-run only for that or for a run that failed. The review never
   approves a pull request that changes the review itself (`claude-review.yml`, `.github/claude-review/`,
   `fork/scripts/ci/claude_review.py`): ask the owner to merge that one. If a suggestion would weaken a safety
   path, decline it in the thread with the reason. Never write `@claude` in a comment: from the owner's account it
   starts the Claude Action.
6. After the merge, bring the local `master` up: `git -C <main checkout> fetch origin`, then, if the main checkout is
   on `master` and clean, `git -C <main checkout> merge --ff-only --no-overwrite-ignore origin/master`. If it is on
   another branch, leave it there (another session may be using it): `git -C <main checkout> fetch origin master:master`
   moves `master` alone. If git refuses because an ignored file is in the way, tell the owner. GitHub deletes the merged
   branch. A squash merge makes a new commit, so cut the next branch from `origin/master`.

The exception is a branch the owner said to keep separate, such as `sq-01-steam-refill`: push it, open no pull request.

**A commit on the local `master`** (a session that still followed the old flow):

1. `git -C <main checkout> fetch origin`, then `git -C <main checkout> log --oneline origin/master..master` lists them.
2. Put them on a branch and push it: `git -C <main checkout> branch <name> master`, then
   `git -C <main checkout> push -u origin <name>`.
3. Move the local `master` back **now, before the pull request exists** (after a merge GitHub deletes the branch), with
   the main checkout on `master` and clean. This clone fetches only `master`, so fetch the branch by name, and move
   `master` only if the fetch worked and `master` is still what was pushed:

   ```bash
   git -C <main checkout> fetch origin +refs/heads/<name>:refs/remotes/origin/<name> &&
       test "$(git -C <main checkout> rev-parse master)" = "$(git -C <main checkout> rev-parse origin/<name>)" &&
       git -C <main checkout> checkout --no-overwrite-ignore -B master origin/master
   ```

   Use this form, not `git reset`: it refuses to overwrite an ignored file (then tell the owner), where `reset --keep`
   and `reset --hard` replace it. A commit that left `master` by mistake is still listed by
   `git -C <main checkout> reflog master`.
4. Open the branch's pull request. The checkout is on `master`, so name the branch:
   `gh pr create -R pvyleta/gaggimate --base master --head <name> --title "..." --body-file <file>`. Then steps 4 and 5
   above.

**Also:**

- Other sessions may be working in the main checkout. Stage only your own hunks. Never use a bare `git stash`.
- Take upstream changes by [upstream-merge.md](fork/docs/runbooks/upstream-merge.md): `git fetch upstream` and `git merge upstream/master` on a branch.
  Its pull request must land as a **merge commit** (`--auto --merge`, never `--squash`): a squash would drop upstream's
  history from `master`. Merge commits are allowed for this (D-20); every other pull request keeps `--squash`.
  Never use GitHub's "Sync fork" button. Never rebase `master`.
- After an upstream merge, run `python -m platformio test -e native -f fork/test_frozen_link` before anything is flashed. A
  failure means the merged module may no longer talk to the bootloader already on the BlackPill. Do not just update the
  test's bytes: tell the owner, and follow the choice in the test's header (fork/docs/architecture/firmware-update.md 13.11).
- The clone is shallow, and a full-history fetch is about 955 MB. Do not unshallow it.

## Documentation conventions

- **Work is tracked in [GitHub Issues](https://github.com/pvyleta/gaggimate/issues)** and on the fork's project board.
  The old task cards, side quests, ledger questions and shelved ideas moved there on 2026-12-09, done ones included;
  [ISSUES.md](fork/docs/ISSUES.md) maps their old IDs (`T-`, `SQ-`, `Q-`) to issues. `gh issue list -R pvyleta/gaggimate`
  prints the queue. A new issue says why, what to do and when it is done (`.github/ISSUE_TEMPLATE/task.yml`); a larger
  piece of work is a parent issue with sub-issues. Labels: `priority: P1` to `P3` (next bullet), `area: ...`, `safety`,
  `needs: owner`, `needs: machine`, `on hold`, `shelved`. When you finish, the issue's closing comment is the handover:
  what changed, what was checked (hard rule 7), what is left.
- **Every open issue has one priority label** (#221). The owner sets the bar; agents follow it:
  - `priority: P1`, do next: safety, the machine's daily use, or something that blocks other work (CI, the restructure).
  - `priority: P2`, worth doing once P1 is clear: reliability, evidence for a safety path, a fix with clear value.
  - `priority: P3`, the backlog: kept, not worked on. Nice to have, cosmetic, on hold, or waiting for something not
    planned.

  When you look for work or suggest what to do next, take P1 and P2 issues only; `gh issue list` takes
  `--label "priority: P1"`. Work on a P3 issue only when the owner names it or raises its priority. An issue you open
  gets a priority by these rules, and your report says which, so the owner can change it. When an issue's worth changes
  (done in part, overtaken, now blocking other work), change its label and say why in a comment.
- The former ledger's IDs (L- facts, R- risks, D- decisions) are never reused; `fork/docs/id-map.md` says where each one
  is now. There is no ledger any more (ADR 29): a finding goes in the issue's closing comment and, if it lasts, in the
  doc of its topic or a dated page of `fork/docs/lab-notebook/`; a decision becomes a new ADR in `fork/docs/adr/`, with
  the next free number.
- A fact carries a status where it is recorded: VERIFIED, DERIVED, UNVERIFIED or BENCH. Search-engine snippets are
  UNVERIFIED leads.
- Write absolute dates (2026-12-07), never "today" or "yesterday".
- **Keep [environment.md](fork/docs/development/environment.md) current.** When you install, remove or upgrade anything the work depends on,
  update it in the same pull request. That covers tools and their versions; Python packages and global npm tools; an
  environment variable, PATH entry or script in `~/bin`; a driver or Windows setting; WSL packages; a CI job, action or
  runner step; a GitHub setting, secret, label, app or ruleset; a reviewer; and Claude Code hooks or settings. Say what,
  which version, how it was installed, why, and the date. Mark a step that was proposed but not done as not done.
- Licence: GaggiMate is CC BY-NC-SA 4.0, and anything added here inherits it. Gaggiuino is CC BY-NC 4.0, and the
  GaggiaBoard V3 hardware files are CC0.
