# UPSTREAM: how to bring in upstream's changes

Run this from top to bottom when the owner asks for upstream's changes. Upstream is
[jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate) (remote `upstream`); never push to it. Commands are for Git
Bash with `export PYTHONUTF8=1`. The clone is shallow: do not unshallow it.

## 1. Look at what is new

```bash
git fetch origin
git fetch upstream master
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
Do not run clang-format on the merge: it would reformat the lines upstream brought in. Add what you resolved to section 7.

## 3. Review for the STM32 port

Read the merged diff (`git diff HEAD^1`) for each of these:

| Look for | Why it matters, and what to do |
|---|---|
| A new ESP32-only call in controller code | The STM32 build fails, or links a stand-in that does nothing. Check what `ports/stm32/stm32_compat` does for it |
| A new source file under `lib/GaggiMateController` or `lib/NanoPbComm` | The STM32 env compiles it. If it is ESP32-only, skip it in `scripts/stm32_sources.py` |
| A new or reprioritised task | On the controller: stack size, a task watchdog mark, a `[diag]` entry. On the module: what the fork runs inside it (`ControllerLog`, `ControllerSlots`) |
| Timing in `Heater`, `DimmedPump`, `ADSAdc`, `Max31855Thermocouple` | The task watchdog's timeouts (STM32-PORT.md section 5) must still hold |
| Thermal-runaway shutoff, 20 s link-loss stop | Keep them. A merge never weakens them |
| The link protocol, J1 framing or OTA messages | The frozen path (STM32-PORT.md 13.11): the bootloader on the board cannot be updated over J1 |
| A new `.github/workflows` file | It arrives enabled. Disable any that publishes releases or builds (RELEASES.md section 4): `gh workflow list -R pvyleta/gaggimate --all` |

## 4. Test and build

One PlatformIO build per working tree at a time. Native tests need `gcc` on PATH (HANDOVER.md section 8).

```bash
python -m platformio test -e native -f test_frozen_link
python -m platformio test -e native -i test_ota_loadtest
python -m platformio run -e controller-stm32-blackpill
bash scripts/build_webui.sh
bash scripts/build_controller_images.sh
python -m platformio run -e display-headless-n16r8
```

**If `test_frozen_link` fails, stop: flash nothing and tell the owner.** The merged module may no longer talk to the
bootloader on the board. The choices are in the test's header and STM32-PORT.md 13.11. Do not just update the bytes.

For a change to the display firmware or the web UI, also run the simulator (AGENTS.md, Testing).

Then compare the stock `controller`. Both take several minutes and build only committed changes. Give each its own
work folder, or the second removes the first one's images:

```bash
GM_COMPARE_DIR=/tmp/gm-compare-base bash scripts/ci/compare_images.sh origin/master controller
GM_COMPARE_DIR=/tmp/gm-compare-up bash scripts/ci/compare_images.sh upstream/master controller
```

- Against `origin/master` it differs only if upstream changed the controller. Then label the pull request
  `stock-binary-changed` and name the upstream commits that did it.
- Against `upstream/master` it **reports differences even when all is well**: the lines the fork adds to upstream's files
  move the line numbers that log calls carry. The fork must change nothing else. Check that every differing instruction
  is a constant load (`movi`, `movi.n`):

```bash
od=$(ls "$HOME"/.platformio/packages/toolchain-xtensa-esp32s3/bin/*-objdump* | head -1)
for s in base head; do
    "$od" -d --no-show-raw-insn /tmp/gm-compare-up/out/$s/controller/firmware.elf | grep -E '^ *[0-9a-f]{8}:' > /tmp/$s.dis
done
diff /tmp/base.dis /tmp/head.dis | grep '^[<>]' | awk '{print $1, $3}' | sort | uniq -c
```

  Anything else listed, or a change of image size, is the fork leaking into the stock build: find it before going on.

## 5. The pull request: a merge commit, not a squash

A squash would drop upstream's history from `master`, and the next merge would conflict with itself. The repository
and the `master merge gate` ruleset allow only squash merges, so **ask the owner before opening the pull request**.
With their yes:

1. Allow merge commits, in both places:
   - repository Settings, General, Pull Requests: tick "Allow merge commits";
   - Settings, Rules, Rulesets, `master merge gate`, "Require a pull request", Allowed merge methods: add Merge.
2. Push, open the pull request, then `gh pr merge <number> -R pvyleta/gaggimate --auto --merge`. **Never `--squash`.**
3. See it through review as usual. Fix review points about upstream's own code only if they matter for this machine;
   answer the rest in their thread.
4. As soon as it has merged, switch both settings back. Check:

```bash
gh api repos/pvyleta/gaggimate --jq .allow_merge_commit
gh api repos/pvyleta/gaggimate/rulesets --jq '.[] | select(.name=="master merge gate") | .id'
gh api repos/pvyleta/gaggimate/rulesets/<id> --jq '.rules[] | select(.type=="pull_request") | .parameters.allowed_merge_methods'
```

The first prints `false` and the last `["squash"]`.

## 6. Onto the machine, when the owner asks

Merging changes nothing on the machine. Tags, releases and flashing need the owner's word.

1. Get the build onto the module as RELEASES.md section 1 says (a release over Wi-Fi, or USB with the machine unplugged
   at the wall). The module brings the BlackPill's controller along at its next start.
2. With the controller log running (`python -u scripts/bench/remote_log.py <file outside the repo>`), check: the boot
   report, `link up`, the controller's version, `proto=` in the module's system-info line, a heat-up and one shot. The
   owner sets the machine up for the shot (PLAN section 3).
3. Record the result in LEDGER.md, and in HANDOVER.md section 2 the upstream commit merged and the newest upstream
   release it contains.

## 7. Merges so far

Keep this current: what conflicted, how it was resolved, and what needed review.

| Date | Upstream head | Conflicts | Notes |
|---|---|---|---|
| 2026-12-08 | `27fe64d` (after `v1.10.0`) | none | Two one-line fixes in `GaggiMateClient` (module side): the UART head start on every boot (#1094), and the UART pump task now above AsyncTCP, priority 11 (#1098). The fork's `ControllerLog::pumpStep()` and log channel run in that task, so they now run above AsyncTCP too; they take one mutex (with priority inheritance) and queue short frames |
