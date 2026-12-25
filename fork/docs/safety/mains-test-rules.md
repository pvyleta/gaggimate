# Rules for work on the machine

These rules hold for every session at the machine: bring-up, flashing, and any test while the machine is on mains.
AGENTS.md hard rule 1 sends every test on mains here, [at-the-machine.md](../runbooks/at-the-machine.md) applies the
rules step by step, and the [hazard log](hazard-log.md) says what each stop guards against.

1. **Mains is lethal.** Flashing over a cable (the ST-Link or the module's USB) and bring-up happen with the machine
   unplugged at the wall, so no load can switch. Probing the board while mains is applied needs an isolation
   transformer, an RCD, an insulated work area and a second person aware. Never touch the board while it is powered from
   mains.
2. **Do not weaken safety code.** Leave the controller's stops untouched: the boiler temperature cut-offs (the latched
   stop of heater and pump on a filtered reading above 170 C or on 10 failed reads of the last 20, where a reading of
   0 C or below counts as failed, and the heater held off until the sensor's first valid read), the 20 s link-loss stop,
   the pump gate's zero-cross watchdog, the STM32 fail-safe and the task watchdog (the numbers here are copies; the
   limits are defined in
   [faults-and-watchdog.md section 1](../architecture/faults-and-watchdog.md#1-the-stops-at-a-glance);
   hazard log H-01 and H-12, formerly R-08). GaggiMate calls its cut-offs "thermal runaway", but they stop the heater
   only on a high reading or a failing sensor. The fork's stop for a heater at full output whose boiler does not warm
   (T-77) is on since 2026-12-12 ([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)); turning it off or
   removing its flags is the owner's call.
3. **No hardware or cable changes** ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)). Unplugging and replugging
   a connector for a test, or lifting the BlackPill out of its socket to flash it, is fine.
4. **Updates of the module over Wi-Fi only from the fork's own releases and test builds, with no process running.**
   This is the one exception to rule 1: such an update may run with the machine on mains, and it brings the controller
   along (SQ-02). The owner updates from a release with Update in the web UI or the app
   ([ADR 17](../adr/0017-the-module-updates-over-wi-fi.md)). An agent may install a release or a test build with
   `fork/scripts/bench/gm.py update` ([ADR 19](../adr/0019-no-nightly-agents-publish-and-install.md)), after
   `fork/scripts/dev/install_needs_owner.py`: a build that changes what switches the heater, pump or valve (the paths in
   that script) waits for the owner's yes (AGENTS.md hard rule 5,
   [ADR 23](../adr/0023-what-an-agent-may-install-without.md)).
   The first such update was done off mains (SQ-05 stage 2, L-179). USB (COM3) and the ST-Link stay the fallback, under
   rule 1. Updates from upstream's releases, which would break the drop-in (formerly R-17), are closed by T-02.
5. **Cables at the machine.**
   - J1 stays connected. Its four wires stay on the module's pins, also while the module is flashed over USB with the
     machine unplugged; that has been done on the machine with no harm (BENCH, L-167, L-171).
   - Before mains goes back on, unplug the module's USB-C and the ST-Link. Whether the module's USB 5 V reaches its 5Vin
     pin, and through J1 the board's 5 V rail, is not recorded (UNVERIFIED,
     [module.md](../hardware/module.md) section 4), and the ST-Link's 3.3 V would meet the board's own 3.3 V rail.
   - The BlackPill's USB-C may stay on the PC on mains, for its log. The board's supply, PSU1, is an isolated module
     rated for 3 kVAC from input to output (DERIVED, [gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) section
     4.2). A laptop on battery adds margin.
6. **One change at a time.** A session at the machine checks one change; the next waits until that one passes.
