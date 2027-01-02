# Lab notebook

The fork's own record: what was measured, tried and found, dated, including what turned out wrong. It is history, kept as
it was recorded: a record is not rewritten when things change, and at most gets a line at its end saying what later
turned out. The reference docs in [`fork/docs/`](../README.md) say how things are now; this says how we learned it. It is
mostly for the people working on the fork, not for upstream.

## How a record looks

A record is one `###` entry on the page of the day it was made.

- `### L-NNN` or `### L-T<issue>-<n>` is a fact that has an ID. Under the heading: a `- **Section:**` line (the topic it
  belongs to), a `- **Status:**` line, the text, and a `**Source:**` line. Code comments and commits cite these IDs;
  [id-map.md](../id-map.md) says where the other IDs of the former ledger went.
- `### <short title>` followed by a `Date: YYYY-MM-DD` line is a finding with no ID, such as a measurement or a hand-off
  that was taken out of a reference doc when that doc was rewritten as it is now.
- The **status** says how far to trust it: VERIFIED (read in source or a datasheet, or built and run on the PC),
  DERIVED (reasoned from the source or the schematic, not seen), UNVERIFIED (not confirmed), BENCH (seen on the machine
  or the bench). It names the part each word covers, for example "VERIFIED (code), BENCH (behaviour)".
- A record whose belief later proved wrong, or whose approach was dropped, ends with one line, **Disproved
  (YYYY-MM-DD):** or **Given up (YYYY-MM-DD):**, that says what turned out instead and links to its entry in
  [dead-ends.md](dead-ends.md).

## How to add one

1. Put it on the page of the day it was observed. A day with no page gets a new `YYYY-MM-DD.md` that starts with
   `# Lab notebook: YYYY-MM-DD` and the intro line the other pages carry.
2. Give it the ID `L-T<issue>-<n>`: the number of the GitHub issue the work belongs to, and `<n>` counting that issue's
   records from 1. IDs are never reused. Use an absolute date in the text, never "today".
3. Set a status, VERIFIED, DERIVED, UNVERIFIED or BENCH, and say what you actually checked: "built" or "host-tested" is
   not "seen on the machine".
4. Place it by its ID number: the plain `L-` records first, then the `L-T` records by issue number, then the entries that
   have no ID. The `doc-refs` CI job needs the heading `### L-T<issue>-<n>` to exist, or a code comment that cites the ID
   fails.
5. Keep private details out: no owner's email, Wi-Fi or AP passwords or LAN addresses, and bench logs stay outside the
   repository.
6. A thing that was thought or tried and turned out wrong goes into [dead-ends.md](dead-ends.md) as one line under its
   topic, and gets a **Disproved** or **Given up** line on the record that stated it.

## The pages

- [2026-12-05](2026-12-05.md): the owner's headless module and its wiring, the independent review of the STM32 shim, and
  the V3 config that grew the stock controller image.
- [2026-12-06](2026-12-06.md): the first day of the STM32 controller: board selection, the fail-safe, task watchdog,
  diagnostics, USB log and post-mortem built, the first run on the owner's BlackPill, the module and the J1 link, and
  the hand-off for the first sessions at the machine.
- [2026-12-07](2026-12-07.md): the first run on mains, autotune and the heater watchdog, the log over J1, commit stamps
  for untagged builds, and the bootloader and slots (SQ-02 stages 0 and 1) run on the board.
- [2026-12-08](2026-12-08.md): the module updates the BlackPill over J1, the first release installed over Wi-Fi and the
  first power-on on mains, the two simulators in WSL2, fault traps, release tooling, CI and the merge gate, and the first
  upstream merge.
- [2026-12-09](2026-12-09.md): the review's fixes (switch resync, zero-cross watchdog, stuck I2C bus, the heater-rise
  check and its shelving), more robust updates, the simulators' safety tests, the batch test of `gaggifree2` on the
  machine, the Claude review in place of CodeRabbit, and the day the machine looked dead.
- [2026-12-10](2026-12-10.md): the release `v1.10.0-gaggifree3` installed on the machine, a brew flip that only woke
  Standby, and the BlackPill sim's CI run times.
- [2026-12-11](2026-12-11.md): the release `v1.10.0-gaggifree4`, installed from Brew with Update in the web UI.
- [2026-12-24](2026-12-24.md): the heater-rise check's first days on the machine, from the records, and four machine
  checks the owner closed without a run.
- [2026-12-25](2026-12-25.md): the heater-rise window in force, read from the log, and its margin on the real boiler.
- [2026-12-29](2026-12-29.md): a weighed shot whose estimated weight started late.
- [2026-12-30](2026-12-30.md): why the display builds in a new worktree got little from the compiler cache.
- [2026-12-31](2026-12-31.md): two weighed coffees 10 g above the estimate, and a count from the first pass of 0.8 bar;
  the wide display's first days on the machine.
- [2027-01-02](2027-01-02.md): why the wide display restarted by itself in Standby.
- [undated](undated.md): three records with no date, about the zero-cross circuit, ADS1015 support and the hardware
  scale, ToF sensor and LED.
- [dead-ends](dead-ends.md): what was thought or tried and turned out wrong or was given up, by topic.

Three archived snapshots left the tree on 2026-12-24 (#480). The links show them as they last stood:

- [handover-2026-12-09](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/handover-2026-12-09.md): the former HANDOVER.md.
- [plan-2026-12](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/plan-2026-12.md): the former PLAN.md.
- [st-link-sitting-2026-12-11](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/st-link-sitting-2026-12-11.md): the bench sheet of the ST-Link sitting of
  [#219](https://github.com/pvyleta/gaggimate/issues/219).
