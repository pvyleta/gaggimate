# Merging upstream's changes

How to bring upstream GaggiMate's changes into the fork: fetch them, merge them on a branch, review them for the STM32
port, test and build, land the merge as a merge commit, and get it onto the machine. It is for the agent who does the
merge; run it from top to bottom. A scheduled Claude task checks upstream every Monday and starts a merge when there is
something new ([environment.md](../development/environment.md)); the owner can also ask for one. The rules behind it are
in [git-workflow.md](../development/git-workflow.md) and AGENTS.md.

## 1. Before you start

- Upstream is [jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate), the remote `upstream`. Never push to it.
- One merge is one issue and one pull request. Work on a branch named `<issue>-upstream-merge`, cut from
  `origin/master`.
- The commands are for Git Bash, from the repository's root, with `export PYTHONUTF8=1`.
- The clone is shallow. Deepen it as section 2 says when needed, but never unshallow it: the full history is about
  955 MB.
- Run one PlatformIO build per working tree at a time. The native tests need `gcc` and `g++` on PATH
  ([environment.md](../development/environment.md)).

## 2. See what is new

```bash
git fetch origin
git fetch upstream master
git merge-base origin/master upstream/master
```

If the last command prints nothing, the two shallow histories do not meet. Deepen both to before the last upstream
commit the fork took (the branch `upstream-base` marks it; [environment.md](../development/environment.md) has the
details) and run it again. If it still prints nothing, stop and tell the owner: every step below needs that commit.

```bash
git fetch --shallow-since=2026-11-20 origin master
git fetch --shallow-since=2026-11-20 upstream master
```

List what is new:

```bash
git log --oneline origin/master..upstream/master
```

If nothing is listed, there is nothing to merge: stop. Otherwise list the files that both upstream and the fork changed
since the merge base. They need the closest look:

```bash
base=$(git merge-base origin/master upstream/master)
comm -12 <(git diff --name-only "$base" upstream/master | sort) \
         <(git diff --name-only --diff-filter=M "$base" origin/master | sort)
```

Also read every upstream change under `lib/GaggiMateController`, `lib/NanoPbComm` and `src/controller`, whether or not
the fork touched the file: the BlackPill's controller is built from them.

## 3. Merge on a branch

```bash
git checkout -b <issue>-upstream-merge origin/master
git merge --no-ff upstream/master
```

Never rebase: `master` is public. Resolve conflicts so that the fork's code stays behind its build flags (`GM_*`,
`GAGGIUINO_V3`) or under `fork/`, as AGENTS.md hard rule 3 asks.

Do not run clang-format over the merge: it would reformat the lines upstream brought in. CI's `format` job allows for
that. When the head holds newer upstream commits than the base, `fork/scripts/ci/check_format.sh` takes the changed lines
against upstream's merged state instead of the base, so upstream's own lines pass as they are. A line you resolved by hand
is checked, so format that one yourself. Files the fork added are checked whole, as always.

Write down what conflicted and how you resolved it, for section 8.

## 4. Review for the STM32 port

Read the merged diff (`git diff HEAD^1`) for each of these points.

| Look for | Why it matters, and what to do |
|---|---|
| A new ESP32-only call in controller code | The STM32 build fails, or links a stand-in that does nothing. Check what the compat shim in `fork/stm32/lib/compat` does for it ([stm32-port.md](../architecture/stm32-port.md) section 2.2) |
| A new source file under `lib/GaggiMateController` or `lib/NanoPbComm` | The STM32 env compiles every file there. If the new one is ESP32-only, skip it in `fork/scripts/build/stm32_sources.py` (stm32-port.md section 2.4) |
| A new task, or a task with a new priority | On the controller: its stack size, a task watchdog mark, and an entry in the `[diag]` lines ([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) sections 3 and 8). On the module: what the fork runs inside upstream's tasks, such as `ControllerLog::pumpStep()` in the UART pump task, and `ControllerSlots` |
| Timing in `Heater`, `DimmedPump`, `ADSAdc` or `Max31855Thermocouple` | The task watchdog's timeouts rest on these pass lengths and must still hold ([stm32-port.md](../architecture/stm32-port.md) section 4.3) |
| The safety stops | A merge never weakens them: the boiler temperature cut-offs (`MAX_SAFE_TEMP`, the failed-read window of `Max31855Thermocouple`, and the heater held off until the sensor's first valid read), the link-loss stop (`PING_TIMEOUT_SECONDS`), `thermalRunawayShutdown()` and `stopOutputs()`, and the fork's own stops hooked into upstream's code: the fail-safe, the task watchdog, the pump gate's zero-cross watchdog and the latch hold. The heater-rise check stays on: `GM_HEATER_RISE_GUARD` and `GM_HEATER_RISE_TRIP` stay set, error 65 stays latched, and the autotune keeps sending its step response ([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)). The limits, their constants and where each lives: [faults-and-watchdog.md](../architecture/faults-and-watchdog.md#1-the-stops-at-a-glance) section 1 |
| The link protocol, the J1 framing or the update messages | These are the frozen path: the bootloader on the board cannot be updated over J1, so the module must keep speaking its form ([firmware-update.md](../architecture/firmware-update.md) section 10). `test_frozen_link` checks it (section 5.1) |
| A new `PROTOCOL_VERSION` in `lib/NanoPbComm/src/Protocol.h` | Both boards must move together. The module brings the BlackPill along at its next start; until then it shows `mismatch` and drives nothing ([gaggimate.md](../architecture/gaggimate.md) section 2.3) |
| A change to the Gaggia Classic machine profiles (`web/src/data/machineProfiles/gaggia-classic.json`, `gaggia-classic-pro.json`) | `web/test/autotune-gains.test.js` pins both profiles' fingerprints (`0e634b902d8ae98b` for `gaggia-classic`, the same hash as `machineProfileHash()` in `MachineProfiles.cpp`). The module saves this fingerprint when a profile is applied; when it changes, the web UI asks for a reload, and a reload plus Save writes the profile's `pid` over the autotuned gains (L-191). So the test fails on purpose: tell the owner before the value is updated |
| A new file under `.github/workflows` | It is active from the push that brings it. Disable any that builds or publishes releases, as upstream's `build.yml`, `build-nightly.yml` and `pr-flash.yml` are, right after that push ([releasing.md](releasing.md)); the release script refuses to run while one is active. `gh workflow list -R pvyleta/gaggimate --all` shows the states |

## 5. Test and build

### 5.1 The frozen link first

```bash
python -m platformio test -e native -f fork/test_frozen_link
```

**If `test_frozen_link` fails, stop: flash nothing and tell the owner.** The merged module may no longer talk to the
bootloader already on the board. Do not just update the recorded bytes. The choices are in the test's header and in
[firmware-update.md](../architecture/firmware-update.md) section 10: keep the old form in the fork, or flash the
bootloader and a slot over the ST-Link together with the module's new firmware and record the new bytes in that same
commit.

### 5.2 Host tests and builds

```bash
python -m platformio test -e native -i test_ota_loadtest
python -m platformio run -e controller-stm32-blackpill
python -m platformio run -e controller
bash scripts/build_webui.sh
bash fork/scripts/build/build_controller_images.sh
python -m platformio run -e display-headless-n16r8
(cd web && node --test)
```

`build_webui.sh` and `build_controller_images.sh` come before the module's build: without them the module serves an
empty web UI and carries no controller to update the BlackPill with. `build_webui.sh` also installs the web app's
packages (`npm ci`), which its tests (`node --test`) need.

### 5.3 The simulators

If upstream changed the display firmware or the web UI, run the display simulator's tests on the merge, and the same tests
on upstream's side alone. A test that fails only on the merge is a regression the fork brought in:

```bash
bash fork/scripts/sim.sh test
bash fork/scripts/sim.sh test --upstream upstream/master
```

If upstream changed anything the controller is built from, run the BlackPill simulator too, with `--slow` when heater or
temperature control changed:

```bash
bash fork/scripts/sim.sh stm32 test --jobs 8
```

Both take minutes; run them in the background. CI runs both on the pull request as well (jobs `sim` and `stm32-sim`).
How the simulators work: [testing.md](../development/testing.md).

### 5.4 The stock controller

Commit the merge first: both comparisons build only committed changes, and each takes several minutes. Give each its own
work folder, or the second removes the first one's images:

```bash
GM_COMPARE_DIR=/tmp/gm-compare-base bash fork/scripts/ci/compare_images.sh origin/master controller
GM_COMPARE_DIR=/tmp/gm-compare-up bash fork/scripts/ci/compare_images.sh upstream/master controller
```

- **Against `origin/master`** the stock `controller` differs only if upstream changed the controller. Then label the pull
  request `stock-binary-changed` and name the upstream commits that did it; CI's `stock` job makes the same comparison
  against the pull request's base and fails without the label.
- **Against `upstream/master`** it reports differences even when all is well: the lines the fork adds to upstream's files
  move the line numbers that log calls carry. Check that nothing else differs:

  ```bash
  python fork/scripts/ci/check_upstream_stock.py /tmp/gm-compare-up/out
  ```

  It accepts a changed constant only if the constant moved by as many lines as its source line did, and no other byte of
  the image may differ apart from the ELF hash and the checksum. The fork's fixes in the shared controller code (such as
  #269, #273 and #355) change the instruction count, and then it stops there and checks no constants. So compare the
  functions instead, against the last merge. Before the new merge lands, build that one the same way:

  ```bash
  GM_COMPARE_HEAD=origin/master GM_COMPARE_DIR=/tmp/gm-compare-old \
      bash fork/scripts/ci/compare_images.sh "$(git merge-base origin/master upstream/master)" controller
  nm=~/.platformio/packages/toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-nm
  sizes() { "$nm" -S -C --defined-only "$1" | awk 'NF > 3 {s = $2; $1 = $2 = $3 = ""; print $0, s}' | sort; }
  for run in old up; do
      out=/tmp/gm-compare-$run/out
      diff <(sizes $out/base/controller/firmware.elf) <(sizes $out/head/controller/firmware.elf) | grep '^[<>]' >/tmp/$run.txt
  done
  diff /tmp/old.txt /tmp/up.txt && echo "the fork changes the same functions as before"
  ```

  A function that only the new merge changes is the fork leaking into the stock build, unless a conflict you resolved
  explains it: find it before going on. On 2026-12-26 both lists were the same.

## 6. The pull request: a merge commit

The merge lands as a merge commit, never as a squash. A squash would drop upstream's history from `master`, and the next
merge would conflict with itself. The repository and its ruleset allow merge commits next to squash merges, permanently
([ADR 20](../adr/0020-merge-commits-allowed-for-upstream-merges.md)), so nothing needs switching; which one a pull request
gets is up to whoever turns auto-merge on.

1. Push the branch and open the pull request as [git-workflow.md](../development/git-workflow.md) says, with `Closes #NN`
   for the merge's issue. Then turn on auto-merge with `gh pr merge <number> -R pvyleta/gaggimate --auto --merge`.
   **Never `--squash` for this one.** Every other pull request keeps `--squash`.
2. See it through review as usual. Fix review points about upstream's own code only if they matter for this machine, and
   answer the rest in their thread. **After any push that changes code or the build, run section 5 again:** its results
   and the images in the work folders belong to the commit that was built.
3. After the merge, check this pull request's own merge commit, not whatever `master` ends in by then:

   ```bash
   git fetch origin master
   sha=$(gh pr view <number> -R pvyleta/gaggimate --json mergeCommit --jq .mergeCommit.oid)
   git log -1 --format=%p "$sha"
   git merge-base --is-ancestor <merged upstream commit> "$sha" && echo contained
   ```

   It must print two parents and `contained`.
4. Move the marker branch `upstream-base`, which the whole-fork review compares against, to the upstream commit you
   merged: `git push origin <merged upstream commit>:refs/heads/upstream-base`.
5. Bring the main checkout's `master` up, as git-workflow.md says under "After the merge".

Never use GitHub's "Sync fork" button: it goes round the review, the tests and the checks above.

## 7. Onto the machine

Merging changes nothing on the machine. Before anything built from the merge is installed, `test_frozen_link` must have
passed on the merged commit (CI's `native` job runs it on every pull request).

1. **Install.** An agent publishes the merge as a test build and installs it over Wi-Fi without asking, under AGENTS.md
   hard rule 5 ([releasing.md](releasing.md)). A release happens only when the owner asks. The module brings the
   BlackPill's controller along at its next start.
2. **Check it** over Wi-Fi, with the controller log running
   (`python -u fork/scripts/bench/remote_log.py <file outside the repo>`):
   - `gm.py update` names the new build on both boards;
   - the log shows the controller's `[boot]` report, the module's `controller update:` lines and `[module] link up`;
   - `gm.py status` reaches `ready`, not `mismatch` (a protocol mismatch, section 4);
   - a heat-up and one shot. The owner sets the machine up for the shot: water in the tank, a portafilter and cup, the drip
     tray in place ([at-the-machine.md](at-the-machine.md)).

   The protocol version itself is in the module's `System info:` line (`proto=` the controller's, `local=` the module's),
   which only the module's own USB log carries.
3. **Record** the result in the merge issue's closing comment, a finding that lasts in a dated page of the
   [lab notebook](../lab-notebook/README.md), and the merge in section 8.

## 8. Merges so far

Keep this current: the upstream commits merged, the newest upstream release they contain, what conflicted and how it was
resolved, and what needed review.

| Date | Upstream merged | Conflicts | What needed review | Detail |
|---|---|---|---|---|
| 2026-12-08 | `459b16f` to `27fe64d`, after `v1.10.0` | none | Module side only, two one-line fixes in `GaggiMateClient`: the UART's head start over BLE on every boot (upstream #1094), and the UART pump task at priority 11, above AsyncTCP (upstream #1098). The fork's `ControllerLog::pumpStep()` and log channel run in that task, so they now run above AsyncTCP too; they take one mutex (with priority inheritance) and queue short frames | Pull request #30; L-185 in the [lab notebook](../lab-notebook/2026-12-08.md) |
| 2026-12-26 | `27fe64d` to `37ae7f67`, after `v1.10.0` | `Controller.cpp`, the disconnect callback: the fork's `activateStandby()` stays (L-158), upstream's `applyConnectionPriority(true)` follows it | The profile cards' colours, the accented font, the `waiting_controller` field and the forget-controller action were carried into the wide project; its standby screen has no "Pair new controller" button, as it has no Bluetooth controller to pair. The stock controller image changes: same-core IPC calls run on the caller's stack (`3906902`). The safety stops, the link protocol and the machine profiles are unchanged | #516 |
| 2026-12-28 | `37ae7f67` to `a224bdb7`, after `v1.10.0` | `Controller.cpp`, `setupWifi()`: upstream loads the new device ID at its end, before the connect event. The fork joins in the background, so `loadIdentity()` runs once the radio is on, before `loop()` can report a join, and before the access point's event. `esp_timer.h` of the simulator: upstream took the same fix, its version stays. Merged without a conflict but doubled, one copy dropped: `esp_reset_reason()` in the simulator's `esp_system.h` (the fork's typed one stays) and `onChangeDose` in `StandardProfileForm.jsx` (upstream's stays) | Display only: a persistent device ID in NVS, over `req:identity` and the mDNS TXT key `id`. No controller source, stock display UI, safety stop, link protocol or machine profile changes | #565 |
| 2026-12-30 | `a224bdb7` to `2c12c801`, after `v1.10.0` | 24 files, nearly all from upstream taking eleven of the fork's own fixes (upstream 1129 to 1133, 1135, 1137, 1146, 1150 to 1152): upstream's version stays, with the fork's additions on top (the boiler step response in the settings form, the error a shot note save shows, the update check in `WebUIPlugin::loop()`). The Bluetooth pump calibration stays the fork's, which already refuses a polynomial model, so upstream's `parseCoeffs()` and its test are left out | Dropped with it: the Git pin of SensorLib 0.2.3 and its rewrite in `compare_images.sh` (upstream moved to 0.2.6, which the registry has), `BUILD_TIMESTAMP` and the pinned build time in `sim.sh`, the `GM_PLATFORM_STM32` flag round the heater's reported duty, `@fork_only` on two simulator tests. The stock controller image changes: upstream's duty fix (`a623f52b`) and SensorLib. The safety stops, the link protocol and the machine profiles are unchanged | #654 |
