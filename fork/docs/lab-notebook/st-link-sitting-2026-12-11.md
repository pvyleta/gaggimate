# The ST-Link sitting of #219, 2026-12-11 (archived)

The bench sheet of the sitting of 2026-12-11 as it was run, kept as written; it sat among the runbooks until it had
run. Its steps are pinned to the commits and the release of that day. The generic steps for the ST-Link are in
[at-the-machine.md](../runbooks/at-the-machine.md) section 4 and [releasing.md](../runbooks/releasing.md) section 7.6,
the test-fault builds in [faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.3, and what the
boards run now in [the docs' README](../README.md#where-things-stand).

The bench sheet for [#219](https://github.com/pvyleta/gaggimate/issues/219): one sitting with the machine unplugged at
the wall and the ST-Link on the BlackPill. It puts bootloader v3 on the board and then checks, in this order:

1. bootloader v3 itself (section 4);
2. the task watchdog's stop when the brew rocker's task stalls (T-83,
   [#174](https://github.com/pvyleta/gaggimate/issues/174) part 2 step 1; section 5);
3. an update over J1 through bootloader v3 (section 6);
4. only if the owner wants them, one flash per fault trap (T-61,
   [#153](https://github.com/pvyleta/gaggimate/issues/153); section 7);
5. the bootloader's `INFO` in the boot that rejects a slot (T-70,
   [#162](https://github.com/pvyleta/gaggimate/issues/162); section 8);
6. the module's rollback of a new image of its own that does not run healthy
   ([#148](https://github.com/pvyleta/gaggimate/issues/148); section 10).

It ends with the BlackPill back on the release the module carries, with bootloader v3 (section 9, run again at the end
of section 10). That release is expected to be `v1.10.0-gaggifree4`, written `<tag>` below.

**The owner's part:** the cables (section 3), one yes to Brew mode (section 5), a yes to the module's test builds if
`install_needs_owner.py` asks for one (section 10), and putting the machine back on mains (section 11). Nothing on the
board is touched. The agent runs every command from the PC.

**Run on 2026-12-11**, all of it passing; what each step showed is on
[#219](https://github.com/pvyleta/gaggimate/issues/219) and in the
[lab notebook](../lab-notebook/2026-12-11.md). The text below is the sheet as it was run.

Written on 2026-12-11 against `origin/master` at `151917db`, the commit `v1.10.0-gaggifree4` was being cut from; section
10 was added the same day against `a8451c0e` (#278). Every expected line below was DERIVED from that code when written;
the run's results are on #219.

## 1. Rules

- [mains-test-rules.md](../safety/mains-test-rules.md) and [at-the-machine.md](../runbooks/at-the-machine.md) apply
  throughout. The machine stays unplugged at the wall from section 3 to section 11, so no load can switch, whatever an
  output does.
- The sitting runs only when the owner asks for it (AGENTS.md hard rule 5). The test images fault on purpose, and none
  may stay on the board: section 9 checks that before mains goes back on.
- One step at a time (mains rules, rule 6). A step starts once the one before has shown what this sheet expects. On
  anything else, stop and go to section 12.
- Bench files stay outside the repo, in `/tmp/219` (Git Bash's name for `%TEMP%\219`). Copy only findings into the
  issue, never a password from the module's log or settings.
- The ST-Link serves one program at a time: `slots_read.py`, `outputs_poll.tcl` and the flashes below never run
  together.

## 2. Before the sitting, on the PC (agent)

Nothing here touches the machine. Run everything from the repository's root in Git Bash.

1. **What the boards run.** `python fork/scripts/bench/gm.py update`: the module and the controller are both on `<tag>`.
2. **The tag has what the sitting tests.** `git fetch origin --tags && git merge-base --is-ancestor 151917db <tag> &&
   echo ok`. `151917db` (#274) brought the test-fault envs, and it comes after `2cda41ae` (#257), the T-70 fix. The
   version number alone does not tell: `v1.10.0-gaggifree3`'s bootloader already reports version 3, without the T-70
   fix. If the check fails, stop: this sheet does not fit that release.
3. **The bench folder and its helpers.** The agent's Bash tool starts a new shell for every call, so each command below
   begins with `. /tmp/219/env.sh`.

   ```bash
   mkdir -p /tmp/219 && cat > /tmp/219/env.sh <<'EOF'
   export PYTHONUTF8=1
   W=/tmp/219
   G="python fork/scripts/bench/gm.py"
   OCD="$USERPROFILE/.platformio/packages/tool-openocd"
   A2L="$USERPROFILE/.platformio/packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-addr2line.exe"
   ocd() { "$OCD/bin/openocd.exe" -s "$OCD/openocd/scripts" -f interface/stlink.cfg -c "transport select swd" \
             -f target/stm32f4x.cfg -c "$1"; }
   # Slot A as env:controller-stm32-blackpill-a's upload writes it (fork/scripts/build/stm32_slot_image.py): the file at
   # 0x08004000, verified, then slot B's first sector (6) erased, so slot A is the only valid slot, and a reset.
   slot_a() { local f; f=$(cygpath -m "$1")
              ocd "init; reset halt; flash write_image erase {$f} 0x08004000 bin; verify_image {$f} 0x08004000 bin; flash erase_sector 0 6 6; reset run; shutdown"; }
   EOF
   . /tmp/219/env.sh && ls "$OCD/bin/openocd.exe" "$A2L"
   ```

4. **The release's own bootloader and slot A.** These come from the release, not from a local build. A build's paths end
   up in its image (`fork/scripts/ci/compare_images.sh`), so a local build at the tag is not byte for byte the module's
   copy, and section 8 needs the module's own build.

   ```bash
   . /tmp/219/env.sh
   gh release download <tag> -R pvyleta/gaggimate -D "$W" -p controller-stm32-blackpill-bootloader.bin \
     -p controller-stm32-blackpill-slot-a.bin
   # The same slot A on trial: same image and header, the confirmed word left erased (the header CRC does not cover it).
   python -c "import sys; sys.path.insert(0, 'fork/scripts/build'); import gm_slot_header as g
   fw = open(sys.argv[1], 'rb').read()[g.HEADER_BYTES:]
   data, info = g.slot_image(fw, 0, seq=1, confirmed=False)
   open(sys.argv[2], 'wb').write(data); print(info['version'])" "$W/controller-stm32-blackpill-slot-a.bin" "$W/slot-a-trial.bin"
   cmp -l "$W/controller-stm32-blackpill-slot-a.bin" "$W/slot-a-trial.bin"   # 4 bytes, 129 to 132: "CONF" against 377
   python -c "import hashlib, sys; print(hashlib.md5(open(sys.argv[1], 'rb').read()[512:]).hexdigest()[:8])" \
     "$W/controller-stm32-blackpill-slot-a.bin"   # the module's slot A build: slots_read.py and the module print these 8
   ```

   The conversion and the `cmp` were tried on `v1.10.0-gaggifree3`'s asset on 2026-12-11: only those four bytes differ.

5. **The test images**, built at the tag. In the session's worktree, with nothing uncommitted: `git switch --detach
   <tag>`, then `python fork/scripts/dev/prepare_checkout.py`, with `GM_BUILD_VERSION` unset. Each kind is one build,
   kept with its ELF for `addr2line`. Kind 9 waits 60 s instead of 20 s before its fault, which gives section 5 time to
   switch the machine to Brew and watch the outputs. Kinds 1 and 3 to 8 are needed only if the owner wants section 7.
   Each build compiles the env again, so run the loop in the background.

   ```bash
   . /tmp/219/env.sh
   for k in 9 1 3 4 5 6 7 8; do
     flags="-DGM_STM32_TEST_FAULT_KIND=$k"; [ "$k" = 9 ] && flags="$flags -DGM_STM32_TEST_FAULT_DELAY_MS=60000"
     PLATFORMIO_BUILD_FLAGS="$flags" python -m platformio run -e controller-stm32-blackpill-faulttest-a || break
     cp .pio/build/controller-stm32-blackpill-faulttest-a/slot.bin "$W/fault-$k.bin"
     cp .pio/build/controller-stm32-blackpill-faulttest-a/firmware.elf "$W/fault-$k.elf"
   done
   ```

   Each build prints `Build version: <tag>` and `slot.bin: slot A, image ... B of 245248 B (..%), version '<tag>',
   confirmed`. The test images carry the release's version string, and only their MD5, which is what the module
   compares, tells them apart. The kind 9 build was tried on 2026-12-11 at `151917db`: it builds, and its image holds
   the test-fault code.

6. **The module's test builds for section 10** ([#148](https://github.com/pvyleta/gaggimate/issues/148)). They need
   `a8451c0e` (#278), which `<tag>` does not have. Make them after step 5's builds, in the same worktree with nothing
   uncommitted, each with `fork/scripts/release/release_fork.sh --test --build` (about 10 minutes, in the background),
   which publishes it as a pre-release (ADR 19), pushes its tag and prints it:

   - **H:** `git switch --detach origin/master`, as it is.
   - **H2:** `git switch -c bench-148-h2 <H's commit> && git commit --allow-empty -m "bench: #148, a second healthy
     build"`. The same code with another version, so that the module has something new to install.
   - **F:** `git switch -c bench-148-f <H's commit>`, add `-DGM_MODULE_TRIAL_NEVER_HEALTHY` to
     `env:display-headless-n16r8`'s `build_flags` in `fork/platformio.ini`, and commit. It never passes the check.

   The two branches stay unmerged; their tags keep the commits. Each build also carries the BlackPill's slot builds of
   its own commit: the release's controller code (only `fork/stm32/test_fault/` changed since `151917db`) with its own
   version stamp.

## 3. Set-up (owner)

1. Switch the machine off and unplug it at the wall. It stays unplugged until section 11.
2. Plug the ST-Link's USB into the PC. The ST-Link is already wired to the BlackPill's SWD pins (PA13, PA14, ground and
   3.3 V), with the BlackPill in its socket, and it powers the BlackPill.
3. Plug the module's USB-C, the port with the CH343 chip, into the PC (COM3). It powers the module, which joins Wi-Fi.
   The module needs its own supply here: the board's 5 V, which J1 normally brings it, comes from mains (DERIVED).
   Wherever this sheet says "restart the module", the agent runs `python fork/scripts/bench/esp_hold_reset.py COM3 2`.
   If the module is on a charger instead, the owner unplugs its USB-C for 2 s.
4. J1 stays connected. The BlackPill's USB-C stays unplugged: the log comes over Wi-Fi, and with that cable plugged in
   next to the ST-Link, the ST-Link's 3.3 V wire would have to come off
   ([at-the-machine.md](../runbooks/at-the-machine.md) section 3).

The agent then keeps the log for the whole sitting, in the background:

```bash
. /tmp/219/env.sh; python -u fork/scripts/bench/remote_log.py "$W/controller.log"
```

It holds the controller's lines and the module's (`[module]`) in one file, across restarts of either board.
`$G log --tail 40` shows the module's copy, which a module restart empties. While the BlackPill runs its bootloader,
nothing comes from the BlackPill. "Expected" below means lines in this log.

## 4. Bootloader v3

1. `python fork/scripts/bench/slots_read.py` shows `bootloader: v2`, and both slots as the last updates left them,
   normally `<tag>` in one, confirmed, and the release before it in the other. Keep the output.
2. Flash the release's bootloader. This writes sector 0 only, verifies it and resets:

   ```bash
   . /tmp/219/env.sh; ocd "program {$(cygpath -m "$W/controller-stm32-blackpill-bootloader.bin")} 0x08000000 verify reset exit"
   ```

   OpenOCD prints `** Verified OK **`.
3. v3 starts the slot that ran before, since both versions read the same slot layout. Expected: `[boot] stop=none` and
   `[slots] slot <X>: image <tag>, seq <n>, confirmed, ... bootloader v3`. `slots_read.py` then shows `bootloader: v3`
   and the slots as in step 1.
4. Restart the module. Expected:

   ```
   [...][I][module] controller update: Brew waits until the controller check has decided (at most 60 s)
   [...][I][module] controller update: application runs, bootloader v3, slot <X> <tag> (<md5>), free slot <Y>; carrying <tag>
   [...][I][module] controller update: up to date
   [...][I][module] controller update: switching to Brew
   ```

   Brew turns the heater output on. Off mains it heats nothing.

This shows that v3 starts the slots v2 wrote and reports its version to the application and, through `INFO`, to the
module.

## 5. T-83: the brew rocker's task stalls (kind 9)

1. Flash the kind 9 image into slot A. This also erases slot B's first sector, so the release is off the board until
   section 6:

   ```bash
   . /tmp/219/env.sh; slot_a "$W/fault-9.bin"
   ```

2. Expected: `[W][test] test-fault build: fault 9 in 60000 ms unless this boot found a record` and `[slots] slot A:
   image <tag>, seq 1, confirmed, 0 boots on trial (0 failed), bootloader v3`. The module went to Standby when the link
   dropped.
3. Once those lines have come, and with the owner's yes: `$G mode brew` (or Brew in the web UI). Then, straight away,
   watch the outputs over SWD until past the fault:

   ```bash
   . /tmp/219/env.sh; "$OCD/bin/openocd.exe" -s "$OCD/openocd/scripts" -f interface/stlink.cfg -c "transport select swd" \
     -f target/stm32f4x.cfg -c "set RESET_FIRST 0" -c "set DURATION_S 90" \
     -f "$(cygpath -m fork/scripts/bench/outputs_poll.tcl)" 2>&1 | tee "$W/outputs-9.txt"
   ```

   Expected: `heater=1(mode 1)` and the other three `0(mode 1)` while Brew heats. At the stop the heater drops to 0
   while still mode 1, which means the fail-safe drove it off, not the reset. All four stay 0 through the reset and the
   next boot. A `read failed` line at the reset is the reset itself.
4. About 62 s after boot the supervisor stops the controller, and 1.4 to 3.8 s later the watchdog resets it. Expected in
   the next boot, with the test line again and no second fault in that boot:

   ```
   [...][I][boot] reset=iwdg,pin csr=0x24000000
   [...][E][boot] stop=task-stall code=11 count=1 boots=1 upms=<about 62000> ipsr=0 task=brew at=0x...
   ```

   A failure looks like `task=steam`, no stop at all, or `stop=usagefault` with `cfsr=0x00010000`. That last one means
   no task of the brew switch's name stopped its slot's mark
   ([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.3).

## 6. An update through bootloader v3

Slot A now holds the kind 9 image, which the module does not carry, and slot B is empty.

1. Restart the module.
2. Expected from the module:

   ```
   controller update: application runs, bootloader v3, slot A <tag> (<md5 of fault-9>), free slot B; carrying <tag>
   controller update: sending the slot B build, <n> B, md5 <8 hex>...
   controller update: the controller verified the image in <about 10> s and restarts into slot B, on trial
   ```

   Then, from the controller: `slot B: image <tag>, seq 2, on trial, 1 boots on trial (0 failed), bootloader v3`; the
   module's `switching to Brew`; about a minute later `slot B confirmed after <60 or a little more> s`; and the module's
   `slot B runs <tag>, confirmed`.
3. `slots_read.py`: slot A is the kind 9 image (seq 1, confirmed), slot B is `<tag>` (seq 2, confirmed, 1 boot word).

This shows v3's receiver on the board taking a whole image from the release's module. It also shows that J1's frozen
format ([firmware-update.md](../architecture/firmware-update.md) section 10, `test_frozen_link`) holds between the two.
What this sitting cannot show is v3's refusal of a `BEGIN` that would erase the only confirmed slot. The release's
module never sends one (it switches back first, firmware-update.md section 8.1 step 4), so the refusal stays host-tested
only (`test_boot_receiver`).

The kind 9 image is now slot A's fallback. Section 7 or 8 replaces it, and section 9 must run before the sitting ends.

## 7. T-61: one flash per trap (only if the owner wants them)

For each kind `k` in 1, 3, 4, 5, 6, 7 and 8:

```bash
. /tmp/219/env.sh; k=1; slot_a "$W/fault-$k.bin"     # then k=3, 4, 5, 6, 7 and 8, one at a time
```

Expected: `[W][test] test-fault build: fault <k> in 20000 ms ...`, the stop about 20 s after boot, the watchdog's reset,
then `reset=iwdg,pin` and the stop's two lines. Compare them with the table in
[faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.3, which has every field. In short:

| Kind | Stop line | Third line |
|---|---|---|
| 1 | `stop=busfault code=5 ... ipsr=5` | `cfsr=0x00008200 hfsr=0x00000000 bfar=0x60000000` |
| 3 | `stop=memmanage code=7 ... ipsr=4` | `cfsr` with `0x00000082`, `mmfar=0x00000000` |
| 4 | `stop=usagefault code=6 ... ipsr=6` | `cfsr=0x02000000` |
| 5 | `stop=memmanage code=7 ... ipsr=4 guard=loop` | `cfsr` with `0x00000082`, `mmfar` in the guard; with MSTKERR (`0x10`), `pc=0x00000000` |
| 6 | `stop=memmanage code=7 ... ipsr=4` | `cfsr=0x00000001`, `pc` a RAM address (`0x2...`) |
| 7 | `stop=memmanage code=7 ... ipsr=4 guard=msp` | `cfsr` with `0x00000082`, `mmfar` from `0x2001fc00` to `0x2001fc1f`, `exc=0xffffffe9` or `0xfffffff9` |
| 8 | `stop=usagefault code=6 ... ipsr=6` | `cfsr=0x02000000`, `pc` in `__aeabi_ldiv0` |

Look up `pc` and `lr` in the image that ran: `"$A2L" -f -C -e "$W/fault-$k.elf" <address>`. The module stays in Standby
through these, so the outputs are already off; section 5 has the outputs check. Each flash erases slot B's first sector
again.

## 8. T-70: the boot that rejects a slot

In the boot where the bootloader rejects a slot, its `INFO` answer must already show that rejection. This matters only
when no other slot can start, because only then does that boot wait for the module and answer it. The module shows the
difference only for its own build, which it must then not send again (D7). So the test puts the module's own slot A
build on trial, alone on the board, and rejects it after ten boots that never confirm.

1. Flash the release's slot A on trial, made in section 2, and in the same command reset the BlackPill ten times, 15 s
   apart. The first trial boot starts with the flash and confirms itself 60 s later while the module is on J1, so the
   resets must follow the flash at once: a separate command started more than about 45 s after the flash lets slot A
   confirm, and nothing gets rejected. This takes about three minutes: run it in the background.

   ```bash
   . /tmp/219/env.sh; slot_a "$W/slot-a-trial.bin" &&
   for i in $(seq 1 10); do sleep 15; ocd "init; reset run; shutdown" >/dev/null 2>&1 && echo "reset $i" || echo "reset $i failed"; done
   ```

2. Expected first: `slot A: image <tag>, seq 1, on trial, 1 boots on trial (0 failed), bootloader v3`. If
   `slot A confirmed after` appears at any point, the trial got away: once the loop has ended (or is stopped), run step 1
   again, which writes the header afresh.
   Boots 2 to 10 log `2 boots on trial` up to `10 boots on trial`, each `(0 failed)`; a line the log misses does not
   matter, since step 3 reads the count from flash. An SWD reset is not a watchdog reset, so each boot word is clean,
   as on the bench of 2026-12-08 ([lab notebook](../lab-notebook/2026-12-08.md)). At the tenth reset the bootloader
   rejects slot A as never confirmed, finds nothing else to start, and waits for the module with the outputs off.
   Nothing more comes from the controller.
3. `python fork/scripts/bench/slots_read.py`. Expected:

   ```
   bootloader: v3
   slot A: GMS1, layout 1, seq 1, size <n>, md5 <the 8 from section 2>..., linked for slot 0, version '<tag>'
     not confirmed, REJECTED (never confirmed), boot words 10: clean, clean, clean, clean, clean, clean, clean, clean, clean, clean
   slot B: erased header
   BKP17R BLRN (in bootloader); ...
   ```

   Optionally, watch the outputs for 30 s as in section 5 (`DURATION_S 30`). All four should read `0(mode 1)`.
4. Restart the module. Its check asks `INFO` of this same boot, which waits for good. Expected:

   ```
   [...][I][module] controller update: bootloader waits, bootloader v3, slot B invalid (-), free slot A; carrying <tag>
   [...][I][module] controller update: slot A holds this build, rejected, not confirmed in 10 boots: not sent again (D7)
   ```

   That is the pass: `INFO` reports the rejection this boot wrote, and it agrees with flash (`REJECTED (never
   confirmed)`, 10 boot words). An older module build words the same note `rejected (reason 2, 10 failed trials)`, which
   means the same: ten boots, none failed. Without the fix, the module would see slot A as not rejected and log `sending
   the slot A build, ...`, which reinstalls the rejected build on a new trial. If that line comes, T-70 failed on the
   board: let the transfer finish, record it, and go on with section 9.
5. The controller does not run again until section 9.

## 9. Back to the release

1. Flash the release's slot A exactly as the release ships it:

   ```bash
   . /tmp/219/env.sh; slot_a "$W/controller-stm32-blackpill-slot-a.bin"
   ```

   Expected: `[boot] stop=none` and `slot A: image <tag>, seq 1, confirmed, 0 boots on trial (0 failed), bootloader v3`.
2. Restart the module. Expected: `application runs, bootloader v3, slot A <tag> (<the 8 from section 2>), free slot B;
   carrying <tag>`, then `up to date`, then `switching to Brew`. `up to date` means that slot A holds, byte for byte,
   the build the module carries.
3. `python fork/scripts/bench/slots_read.py`: `bootloader: v3`; slot A `<tag>`, seq 1, confirmed, not rejected, no boot
   words; `slot B: erased header`. No test image can start: slot B stays invalid until the next release fills it, as
   after any recovery flash ([releasing.md](../runbooks/releasing.md) section 7.6).
4. `$G update`: the module and the controller are both on `<tag>`.

## 10. The module's rollback (#148)

This is the module's own update, not the BlackPill's: a new module image runs on trial and is kept only once it runs
healthy, otherwise the image before it comes back ([ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md),
[gaggimate.md](../architecture/gaggimate.md) section 5.2). It installs the test builds of section 2 step 6 over Wi-Fi,
`<H>`, `<H2>` and `<F>` below, and ends with both boards on `<tag>`. Every install also brings the BlackPill to the
build's own slot build, through bootloader v3. Before each install the agent runs
`python fork/scripts/dev/install_needs_owner.py <module> <controller> <new tag>`, with the two versions that
`$G update` alone prints: exit 1 or 2 waits for the owner's yes.

1. **A healthy build is kept, and the bootloader started it on trial.** `$G update <H>`. Expected, besides the
   controller update's lines for H's slot build:

   ```
   [...][I][module] module image: <H> runs on trial: kept once healthy after 60 s, back to slot app<n> if not healthy by 180 s
   [...][I][module] module image: <H> kept: healthy after <60 or 61> s
   ```

   If H says `was not started on trial (state new): this module's bootloader does not roll images back` instead, the
   bootloader has no rollback after all (#148 point 3): skip steps 2 and 3 and go to step 4.
   Then restart the module. Expected: `module image: <H> runs, kept (not on trial)`, and `controller update: up to date`.
2. **A restart during the trial brings the image before back.** In the background, `$G update <H2> --wait 150`. At the
   same time, restart the module as soon as H2 says it runs on trial, well inside its first 60 s:

   ```bash
   . /tmp/219/env.sh; until grep -q "module image: <H2> runs on trial" "$W/controller.log"; do sleep 1; done
   python fork/scripts/bench/esp_hold_reset.py COM3 2
   ```

   Expected: H starts again, and its first lines are

   ```
   [...][I][module] module image: slot app<m> holds <H2>, rolled back: restarted during its trial (crash, watchdog, power cut or restart)
   [...][I][module] module image: <H> runs, kept (not on trial)
   ```

   The controller update's lines end with `up to date`; before that they may show H2's transfer, cut by the restart,
   being ended. `gm.py update <H2>` stops with `not running <H2> on both boards in time`, as it should. `$G update`
   shows the module on `<H>`.
3. **A build that never passes goes back by itself.** `$G update <F>`, then wait 4 minutes. `gm.py` may report F as
   installed: it is healthy apart from the bench flag, and goes back only at its deadline. Expected:

   ```
   [...][I][module] module image: <F> runs on trial: kept once healthy after 60 s, back to slot app<n> if not healthy by 180 s
   [...][I][module] module image: not kept yet after <60 or 61> s: a bench build that never passes[; an update runs]
   [...][I][module] module image: a bench build that never passes after <180 or 181> s: rolling back to slot app<n>
   ```

   The first of these ends with `; an update runs` while F's controller update over J1 still runs. The last line may be
   missing, since the module restarts 100 ms after it. If that update still runs at 180 s, the rollback waits for it to
   end, at most until 300 s, and the line gives that time instead. Then H starts:

   ```
   [...][I][module] module image: slot app<m> holds <F>, rolled back: its check failed (a bench build that never passes)
   [...][I][module] module image: <H> runs, kept (not on trial)
   [...][I][module] controller update: slot <X> already holds this build, confirmed: switching to it with no transfer (D8)
   ```

   `$G update` shows the module on `<H>`. Optional, while F is on trial: `$G update <tag>` fails with `the install
   failed; the module keeps the build it had`, because ESP-IDF refuses an update while the running image is on trial.
   If it installs instead, the module ends on `<tag>`, which step 4 wants anyway: note it and go on with step 4.
4. **Both boards back on the release.** `$G update <tag>`. `<tag>` has no rollback, so it is kept at once, and it
   brings the BlackPill to its own build. Then run section 9 again: it leaves slot A as the release ships it and slot B
   erased, which shows that no test build is left on the BlackPill. The module's other slot keeps H, which nothing
   boots.

## 11. Back on mains

1. Owner: unplug the ST-Link's USB and the module's USB-C from the PC (mains rules, rule 5). J1 stays connected.
2. Owner: plug the machine in at the wall and switch it on.
3. Agent: `$G log --tail 60` shows `reset=por,bor,pin`, `stop=none`, the slot A line with `bootloader v3`, and the
   module's `up to date`. `$G update` shows both boards on `<tag>`. Say what both boards run now.

## 12. If something goes wrong

- **A flash fails or does not verify.** Run it again. The ST-Link reaches the chip whatever runs on it, because the
  bootloader never takes PA13 or PA14.
- **Nothing starts after the bootloader flash.** `slots_read.py` shows what the bootloader found, and section 9's flash
  gives it a valid slot A.
- **A step shows something this sheet does not expect.** Stop, keep the log, run section 9, and record what was seen.
- **Bootloader v3 itself misbehaves.** Building `controller-stm32-blackpill` at the tag and uploading it (`python -m
  platformio run -e controller-stm32-blackpill -t upload`) writes the controller without a bootloader at `0x08000000`
  ([firmware-update.md](../architecture/firmware-update.md) section 11.5). Until a bootloader and slot A are flashed
  again, the module can no longer update the BlackPill (`no answer to INFO`).
- **The module stays on a test build, or drops off Wi-Fi, in section 10.** `$G update <tag>`; if the module cannot be
  reached, flash `<tag>` over COM3 ([releasing.md](../runbooks/releasing.md) section 7.5), then run section 9 again.
- **Mains stays off until section 9 has passed**, the second time if section 10 ran. Its `up to date` and
  `slots_read.py` are what show that no test image is left.

## 13. What to record

- #219's closing comment: what each step showed (the lines above, `slots_read.py`'s output, the outputs watch), and what
  was skipped or dropped. What was seen there is BENCH, off mains.
- On #174: whether part 2 step 1 passed. On #153: what each trap left, if section 7 ran. On #148: the module's lines
  of section 10, step by step; with all three passing, #148 can close.
- What lasts goes in a dated page of the [lab notebook](../lab-notebook/README.md). A pull request after the sitting
  then updates the docs: bootloader v3 on the board in [firmware-update.md](../architecture/firmware-update.md) sections
  3 and 12, the board results in [faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.4, the
  rollback in [module.md](../hardware/module.md) section 5.3 (BENCH), and the state of things in
  [the docs' README](../README.md).
