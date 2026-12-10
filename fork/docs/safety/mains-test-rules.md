# Rules for work on the machine

## 3. Rules that apply to every phase

1. **Mains is lethal.** All bring-up (phases 4 and 5) happens with the machine unplugged
   from mains, so no load can switch. Probing the board while mains is applied needs an
   isolation transformer, an RCD, an insulated work area and a second person aware. Never
   touch the board while it is powered from mains.
2. **Do not weaken safety code.** Leave the controller's boiler temperature cut-offs and its
   20 s link-loss stop untouched (R-08). GaggiMate calls its cut-offs "thermal runaway", but
   they stop the heater only on a reading above 170 C or a failing sensor; on the BlackPill
   the fork adds a stop for a heater at full output whose boiler does not warm (T-77), which the owner shelved and switched off on 2026-12-09 (D-T95-1).
3. **No hardware or cable changes** ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)). Unplugging and replugging a connector for a
   test, or lifting the BlackPill out of its socket to flash it, is fine.
4. **Updates of the module over Wi-Fi only from the fork's own releases, with no process
   running.** The rehearsal is done: SQ-05 stage 2 installed a release off mains (L-179).
   The module may update from a release with Update in the web UI or the app (owner,
   2026-12-08, D-17), and an agent may install a release or a test build with
   `fork/scripts/bench/gm.py update` while the machine is on mains (owner, 2026-12-08, D-19;
   AGENTS.md hard rule 5, which keeps for the owner's yes any build that changes the
   controller, the J1 link or the module's process code, read from the diff, D-T80-1). Either brings
   the controller along (SQ-02). USB (COM3) and the ST-Link stay the fallback. R-17 is
   fixed in firmware (T-02).
5. **Keep the firmware diff small and isolated** (build flags, the shim under `fork/stm32/lib`,
   per-env pin flags) so rebasing on `upstream/master` stays cheap.
6. **One thing at a time.** Each phase has a gate. Do not start the next phase until the
   gate passes.
