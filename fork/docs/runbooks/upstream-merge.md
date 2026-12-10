# UPSTREAM: how to bring in upstream's changes

Run this from top to bottom when the owner asks for upstream's changes. Upstream is
[jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate) (remote `upstream`); never push to it. Commands are for Git
Bash with `export PYTHONUTF8=1`. The clone is shallow: do not unshallow it.

## 1. Look at what is new

```bash
git fetch origin
git fetch upstream master
git merge-base origin/master upstream/master
```

The clone is shallow, so the two histories may not meet. If the last command prints nothing, deepen both (fork/docs/development/environment.md
section 4.1) and run it again. Still nothing: stop and tell the owner, because every step below needs that commit.

```bash
git fetch --shallow-since=2026-11-20 origin master
git fetch --shallow-since=2026-11-20 upstream master
```

Then list what is new:

```bash
git log --oneline origin/master..upstream/master
```

Nothing listed: stop. Otherwise list the files upstream changed that the fork has changed too. These need the closest
look:

```bash
base=$(git merge-base origin/master upstream/master)
comm -12 <(git diff --name-only "$base" upstream/master | sort) \
         <(git diff --name-only --diff-filter=M "$base" origin/master | sort)
```

Also read every upstream change under `lib/GaggiMateController`, `lib/NanoPbComm` and `src/controller`, whether or not
the fork touched the file: the STM32 controller builds from them.

## 2. Merge, never rebase

```bash
git checkout -b t-NN-upstream-merge origin/master
git merge --no-ff upstream/master
```

`master` is public, so it is never rebased. Resolve conflicts so that the fork's code stays behind its build flags.
Do not run clang-format on the merge: it would reformat the lines upstream brought in. CI's `format` job checks the lines that
differ from upstream's side of the merge, so upstream's own lines do not fail it; a line you resolved by hand does, and you
format that one yourself. Add what you resolved to section 7.

## 3. Review for the STM32 port

Read the merged diff (`git diff HEAD^1`) for each of these:

| Look for | Why it matters, and what to do |
|---|---|
| A new ESP32-only call in controller code | The STM32 build fails, or links a stand-in that does nothing. Check what `fork/stm32/lib/compat` does for it |
| A new source file under `lib/GaggiMateController` or `lib/NanoPbComm` | The STM32 env compiles it. If it is ESP32-only, skip it in `fork/scripts/build/stm32_sources.py` |
| A new or reprioritised task | On the controller: stack size, a task watchdog mark, a `[diag]` entry. On the module: what the fork runs inside it (`ControllerLog`, `ControllerSlots`) |
| Timing in `Heater`, `DimmedPump`, `ADSAdc`, `Max31855Thermocouple` | The task watchdog's timeouts (fork/docs/architecture/stm32-port.md section 4.3) must still hold |
| Thermal-runaway shutoff, 20 s link-loss stop | Keep them. A merge never weakens them |
| The link protocol, J1 framing or OTA messages | The frozen path (fork/docs/architecture/firmware-update.md section 10): the bootloader on the board cannot be updated over J1 |
| A new `.github/workflows` file | It arrives enabled. Disable any that publishes releases or builds (fork/docs/runbooks/releasing.md section 4): `gh workflow list -R pvyleta/gaggimate --all` |

## 4. Test and build

One PlatformIO build per working tree at a time. Native tests need `gcc` on PATH (fork/docs/development/troubleshooting.md section 8).

```bash
python -m platformio test -e native -f fork/test_frozen_link
python -m platformio test -e native -i test_ota_loadtest
python -m platformio run -e controller-stm32-blackpill
bash scripts/build_webui.sh
bash fork/scripts/build/build_controller_images.sh
python -m platformio run -e display-headless-n16r8
```

**If `test_frozen_link` fails, stop: flash nothing and tell the owner.** The merged module may no longer talk to the
bootloader on the board. The choices are in the test's header and fork/docs/architecture/firmware-update.md section 10. Do not just update the bytes.

For a change to the display firmware or the web UI, also run the simulator (AGENTS.md, Testing). After every upstream
merge, run its tests on the merge and on upstream's side alone; a test that fails only on the merge is a regression:

```bash
bash fork/scripts/sim.sh test
bash fork/scripts/sim.sh test --upstream upstream/master
```

Then compare the stock `controller`. Both take several minutes and build only committed changes. Give each its own
work folder, or the second removes the first one's images:

```bash
GM_COMPARE_DIR=/tmp/gm-compare-base bash fork/scripts/ci/compare_images.sh origin/master controller
GM_COMPARE_DIR=/tmp/gm-compare-up bash fork/scripts/ci/compare_images.sh upstream/master controller
```

- Against `origin/master` it differs only if upstream changed the controller. Then label the pull request
  `stock-binary-changed` and name the upstream commits that did it.
- Against `upstream/master` it **reports differences even when all is well**: the lines the fork adds to upstream's files
  move the line numbers that log calls carry. Check that nothing else differs:

```bash
python fork/scripts/ci/check_upstream_stock.py /tmp/gm-compare-up/out
```

  It must end with `0 other differences`. It accepts a changed constant only if it moved by as many lines as its source
  line did, and no other byte of the image may differ apart from the ELF hash and the checksum. Anything else is the fork
  leaking into the stock build: find it before going on.

## 5. The pull request: a merge commit, not a squash

A squash would drop upstream's history from `master`, and the next merge would conflict with itself. The repository
and the `master merge gate` ruleset allow merge commits next to squash merges, permanently (D-20), so nothing
needs switching. Which one a pull request gets is up to whoever turns auto-merge on.

1. Push, open the pull request, then `gh pr merge <number> -R pvyleta/gaggimate --auto --merge`. **Never `--squash`**
   for this one. Every other pull request keeps `--squash`.
2. See it through review as usual. Fix review points about upstream's own code only if they matter for this machine;
   answer the rest in their thread. **After any push that changes code or the build, run section 4 again:** its results
   and the images in the work folders belong to the commit that was built.
3. After it has merged, check this pull request's own merge commit, not whatever `master` ends in by then:

```bash
git fetch origin master
sha=$(gh pr view <number> -R pvyleta/gaggimate --json mergeCommit --jq .mergeCommit.oid)
git log -1 --format=%p "$sha"
git merge-base --is-ancestor <merged upstream commit> "$sha" && echo contained
```

4. It must print two parents and `contained`. Then move the marker branch that the whole-fork review compares against:
   `git push origin <merged upstream commit>:refs/heads/upstream-base`.

Do not use GitHub's "Sync fork" button: it goes round the review, the tests and the checks above.

## 6. Onto the machine, when the owner asks

Merging changes nothing on the machine. Tags, releases and flashing need the owner's word.

1. Get the build onto the module as fork/docs/runbooks/releasing.md section 1 says (a release over Wi-Fi, or USB with the machine unplugged
   at the wall). The module brings the BlackPill's controller along at its next start.
2. With the controller log running (`python -u fork/scripts/bench/remote_log.py <file outside the repo>`), check: the boot
   report, `link up`, the controller's version, `proto=` in the module's system-info line, a heat-up and one shot. The
   owner sets the machine up for the shot (mains-test-rules.md section 3).
3. Record the result in the merge issue's closing comment, a finding that lasts in a dated page of
   `fork/docs/lab-notebook/`, and the upstream commit merged and the newest upstream release it contains under
   "Merges so far" below.

## 7. Merges so far

Keep this current: what conflicted, how it was resolved, and what needed review.

| Date | Upstream head | Conflicts | Notes |
|---|---|---|---|
| 2026-12-08 | `27fe64d` (after `v1.10.0`) | none | Two one-line fixes in `GaggiMateClient` (module side): the UART head start on every boot (#1094), and the UART pump task now above AsyncTCP, priority 11 (#1098). The fork's `ControllerLog::pumpStep()` and log channel run in that task, so they now run above AsyncTCP too; they take one mutex (with priority inheritance) and queue short frames |

## Facts to fold in (from the architecture docs' cleanup, #209)

Moved here on 2026-12-10 as they were recorded; this doc's own cleanup folds them into its text.

From L-191 (T-28, 2026-12-09). `web/test/autotune-gains.test.js` pins the fingerprints of both Gaggia Classic machine
profiles (`0e634b902d8ae98b` for `gaggia-classic`, the same hash as `machineProfileHash()` in `MachineProfiles.cpp`). The
module saves this fingerprint when a profile is applied; when it changes, the web UI asks for a reload, and a reload plus
Save writes the profile's `pid` over autotuned gains. So if an upstream merge changes either profile, this test fails on
purpose: tell the owner before the value is updated.
