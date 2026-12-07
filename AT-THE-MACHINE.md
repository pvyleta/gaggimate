# AT THE MACHINE: the owner's hand-off for T-10 and T-11 (then T-12)

**Status 2026-12-06:** T-10 done, T-11 skipped by the owner, T-12 and T-13 done (both boards run GaggiMate, mains still
unplugged). Flashing the BlackPill goes over the owner's ST-Link, not DFU. T-20 fixed the same evening (a link drop now ends the running brew, L-158). Next is T-14
(mains tests); T-21 (SD card) is open. Results: LEDGER L-155 and L-157.

Written 2026-12-06, when every card that needs no machine was done. Both firmwares build and
all the safety code is in: outputs off on every fault, a watchdog over the control tasks, the
stop reason kept across the reset, and a log that never holds up the controller. **Nothing has
run on hardware yet.** This page is the plan for your first sessions at the machine.

## How to run it

Open a Claude session in this repo, on branch `master`, and say
**"Do T-10 from TASKS.md"**. When it is done, start a new session with "Do T-11", then "Do
T-12". The agent runs the PC side (commands, logs, records). You do the physical steps and
read out what you see. Photos help: the agent can read a picture of a chip marking or a wiring
run.

**Safety, for all three cards:** the machine stays unplugged at the wall from the moment you
open it. The one exception is step 0 below, done with the machine closed and in normal use.
Nothing in T-10 to T-13 needs mains. PLAN section 3 has the rules.

## Bring

- A data-capable USB-C cable, and a second one if the module and the BlackPill are both
  reached from the PC.
- A multimeter (T-12).
- A screwdriver to open the machine, and a torch plus a phone camera or magnifier for small
  markings.
- The PC with this repo. PlatformIO is installed. If you flashed Gaggiuino with
  STM32CubeProgrammer, keep it installed: it brings a working DFU driver.
- A **backup folder outside this repo** and outside any public sync. Decide where before T-11:
  the module's flash can hold your Wi-Fi password.

## T-10: read the machine facts, in this order

0. **Machine closed, on, Gaggiuino running.** In the Gaggiuino web UI, write down or screenshot:
   - the pressure transducer range (Q-11);
   - the firmware versions shown, both the STM32 release and the headless/UI version (Q-13);
   - any calibration values you would want back: temperature offset, pump and PSM settings,
     scales. Screenshots of every settings page are cheap insurance.

   Then switch off and unplug at the wall.
1. **U4, the ADC chip:** does it read ADS1015 or ADS1115 (Q-01)? The text is tiny, so take a
   photo. If it is ADS1115 the agent drops one build flag and rebuilds.
2. **BlackPill, installed:** can you reach its USB-C port and its BOOT0 and NRST buttons
   without removing anything (Q-12)? If not, it comes out of its socket for flashing, which is
   allowed. If the crystal's marking is easy to see (25.000 or 8.000), note it (R-18, low
   priority).
3. **J9 (SSR2):** is anything connected to it, and what (Q-05)? GaggiMate drives it as a
   grinder relay.
4. **Headless module wiring, by pin, not by wire colour** (L-134, L-135): J1 5 V to 5Vin, GND to
   GND, and which J1 wire lands on GPIO17 and which on GPIO18. Check that the SD reader is on
   GPIO10 to 13. Photos of both sides of the module help.
5. **Gaggiuino files (Q-13):** do you have the exact STM32 release file and the headless loader
   and images that are on the machine now? If not, the agent can help find them from the
   versions in step 0. These files are the rollback for the BlackPill, so T-12 must not start
   without them.

## T-11: back up both boards

1. Unplug the J1 cable **at the module** before connecting it to the PC. Many dev boards tie USB
   5 V to their 5 V pin.
2. Connect the module's USB-C to the PC. On two-port N16R8 boards the agent will tell you which
   port to use.
3. The agent reads the full 16 MB flash twice with esptool and compares the SHA-256 hashes. The
   files go into your backup folder, and the repo records only that folder's location.
4. Optional: read the BlackPill over DFU. Hold BOOT0, tap NRST, then release BOOT0. If Windows
   has no DFU driver, the agent will tell you what to install. The read may be refused
   (read-protected); the Gaggiuino release file is then the fallback.

## T-12, for planning: first GaggiMate flash of the controller

This step replaces Gaggiuino on the BlackPill; the rollback is the release file from T-10
step 5. The machine stays unplugged. You will:

- measure J1 pin 1 with only the BlackPill's USB connected, to see whether USB powers the board;
- put the BlackPill in DFU mode (same buttons as above) for flashing;
- check the inputs while the agent reads the USB log: the thermocouple at room temperature
  and unplugged, the pressure reading open to air, and the brew and steam switches;
- flash two deliberate test-fault builds, one at a time, and check that the outputs go off and
  that the next boot names the fault.

The agent keeps a reader on the log the whole time.

## Parked decisions (no action needed now)

- **Release numbering (Q-15):** closed: no tags, no releases (D-14). Both boards are flashed over
  the ST-Link and USB; builds are named by commit, `v0.0.0-g<sha>` (L-166).
- **GitHub Actions on the fork (T-16):** turned off for the whole fork on 2026-12-06, so a push
  starts no workflow. The card stays open until a release is wanted.
