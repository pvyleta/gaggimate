# Architecture decision records

An architecture decision record (ADR) keeps one decision with the reasons for it. Every ADR has the same parts:

```
# N. Title

- **Status:** Accepted | Superseded by [ADR M](...) | Accepted; amended by [ADR M](...) | Rejected
- **Date:** YYYY-MM-DD
- **Decided by:** Owner | Owner and assistant | ...
- **Was:** D-NN in the ledger (only ADRs 1 to 26)

## Context
Why a decision was needed: the forces, and the alternatives that were on the table.

## Decision
What was decided, in the present tense and in full sentences.

## Consequences
What follows, good and bad, and what it constrains.
```

An ADR records what was decided at its date, and is not rewritten when things change. A decision that a newer one replaces
whole is **Superseded**, and one that a newer one changes in part is **Accepted; amended**; each says so in its status, and
the newer ADR names the older one in its Context. A design that was considered and turned down, with lasting reasons, is a
**Rejected** ADR whose Decision starts "Not done", so the reasons are not lost. What is true now is in the reference docs.

## Numbers

Numbers 1 to 26 were the former ledger's D- entries, and their numbers were kept (the Was column). Numbers 2 to 5 and 9 are
missing because those entries were removed from the ledger on 2026-12-06, in commit `ba6627a`, when
[ADR 11](0011-goal-a-drop-in-software-swap.md) narrowed the goal to a drop-in software swap. They belonged to the first
plan, which put an ESP32-S3 adapter (the RedPill) in the BlackPill's socket and added a square touch display, and which
rejected an STM32 port: D-02 (a simple touch display), D-03 (the adapter), D-04 (no STM32 port, for now), D-05 (a square
480x480 panel) and D-09 (order the RedPill). They were never ADRs, and the numbers are not reused. ADR 11's Context names
what they decided, and `git show ba6627a^:LEDGER.md` has their rows. Numbers from 27 on were written as ADRs.

Number 50 came with [pull request 388](https://github.com/pvyleta/gaggimate/pull/388) (the boost warm-up), merged 2026-12-24.

## Adding an ADR

1. Take the next free number, and a file name `NNNN-short-title.md` in this folder.
2. Write it in the format above, in plain, short sentences, with absolute dates.
3. If it replaces or changes an earlier ADR, set that ADR's status and name the earlier one in the new Context.
4. Add a row to the table below, with a link.
5. Open a pull request, as for any change ([git-workflow.md](../development/git-workflow.md)).

## Index

| ADR | Decision | Status | Date | Was |
|---|---|---|---|---|
| [1](0001-target-board-the-socketed-blackpill-gaggiuino.md) | Target board: the socketed-BlackPill Gaggiuino PCB v3 | Accepted | 2026-12-05 | D-01 |
| [6](0006-fork-jniebuhr-gaggimate-on-github.md) | Fork jniebuhr/gaggimate on GitHub | Accepted; amended by ADR 28 | 2026-12-05 | D-06 |
| [7](0007-patch-adsadc-for-the-ads1015-behind.md) | Patch ADSAdc for the ADS1015 behind a build flag | Accepted | 2026-12-05 | D-07 |
| [8](0008-skip-board-detection-in-the-gaggiuino.md) | Skip board detection in the Gaggiuino V3 build | Accepted; amended by ADR 30 | 2026-12-05 | D-08 |
| [10](0010-display-the-owner-generic-esp32-s3.md) | Display: the owner's generic ESP32-S3 N16R8 module | Accepted; amended by ADR 47 | 2026-12-05 | D-10 |
| [11](0011-goal-a-drop-in-software-swap.md) | Goal: a drop-in software swap on unchanged hardware | Accepted; amended by ADR 47 | 2026-12-06 | D-11 |
| [12](0012-weight-targets-without-a-scale-upstream.md) | Weight targets without a scale: upstream's virtual scale | Accepted | 2026-12-06 | D-12 |
| [13](0013-the-work-lives-on-the-fork.md) | The work lives on the fork's master | Accepted; amended by ADR 15 | 2026-12-07 | D-13 |
| [14](0014-no-tags-and-no-releases-builds.md) | No tags and no releases; builds named by their commit | Superseded by ADR 17; the tag word renamed by ADR 40 | 2026-12-07 | D-14 |
| [15](0015-changes-land-through-pull-requests.md) | Changes land through pull requests | Accepted; amended by ADR 20 and ADR 21 | 2026-12-08 | D-15 |
| [16](0016-the-fork-code-at-upstream-bar.md) | The fork's code at upstream's bar, not sent upstream | Accepted; amended by ADR 18 | 2026-12-08 | D-16 |
| [17](0017-the-module-updates-over-wi-fi.md) | The module updates over Wi-Fi from the fork's releases | Accepted; amended by ADR 19, ADR 39 and ADR 40 | 2026-12-08 | D-17 |
| [18](0018-helpful-ids-stay-in-code-comments.md) | Helpful IDs stay in code comments | Accepted | 2026-12-08 | D-18 |
| [19](0019-no-nightly-agents-publish-and-install.md) | No nightly; agents publish and install test builds | Accepted; amended by ADRs 23, 40 and 57 | 2026-12-08 | D-19 |
| [20](0020-merge-commits-allowed-for-upstream-merges.md) | Merge commits allowed for upstream merges | Accepted | 2026-12-08 | D-20 |
| [21](0021-a-claude-review-replaces-coderabbit-in.md) | A Claude review replaces CodeRabbit in the merge gate | Accepted; amended by ADR 37, ADR 38, ADR 51 and ADR 52 | 2026-12-09 | D-21 |
| [22](0022-one-file-per-ledger-entry-and.md) | One file per ledger entry and card | Superseded by ADR 27 and ADR 29 | 2026-12-09 | D-T74-1 |
| [23](0023-what-an-agent-may-install-without.md) | What an agent may install without asking | Superseded by [ADR 57](0057-agents-install-firmware-without-asking.md) | 2026-12-09 | D-T80-1 |
| [24](0024-the-standby-timeout-caps-a-steam.md) | The standby timeout caps a steam rocker left on | Accepted | 2026-12-09 | D-T82-1 |
| [25](0025-ci-runs-the-blackpill-sim-robot.md) | CI runs the BlackPill sim's Robot tests | Accepted | 2026-12-09 | D-T87-1 |
| [26](0026-the-heater-rise-check-is-off.md) | The heater-rise check is off and shelved | Superseded by ADR 43; amended by #312 (the latch hold) | 2026-12-09 | D-T95-1 |
| [27](0027-work-is-tracked-in-github-issues.md) | Work is tracked in GitHub Issues | Accepted; amended (the project board is closed) | 2026-12-09 | |
| [28](0028-the-fork-own-files-live-under-fork.md) | The fork's own files live under fork/ | Accepted; amended by ADR 35 | 2026-12-09 | |
| [29](0029-docs-with-standard-names.md) | Docs with standard names; the ledger split up | Accepted | 2026-12-10 | |
| [30](0030-remove-the-boot-time-hardware-check.md) | The boot-time hardware check goes | Accepted | 2026-12-10 | |
| [31](0031-no-usb-cable-between-the-boards-for-the-log.md) | No USB cable between the boards for the controller's log | Rejected | 2026-12-07 | |
| [32](0032-no-per-edge-timer-for-the-pump-gate.md) | No per-edge hardware timer for the pump's gate | Rejected | 2026-12-09 | |
| [33](0033-pressure-at-idle-is-left-as-it-is.md) | Pressure at idle is left as it is | Accepted | 2026-12-10 | |
| [34](0034-the-claude-review-runs-on-opus-and-is-terse.md) | The Claude review runs on Opus and is terse | Accepted | 2026-12-10 | |
| [35](0035-generic-display-hooks-need-no-build-flag.md) | Generic hooks in upstream's display files need no build flag | Accepted; amends ADR 28 | 2026-12-10 | |
| [36](0036-blackpills-are-assumed-the-less-favourable-variant.md) | BlackPills are assumed to be the less favourable variant | Accepted | 2026-12-10 | |
| [37](0037-the-claude-review-approves-changes-to-itself.md) | The Claude review approves changes to itself | Accepted; amended by ADR 41 | 2026-12-11 | |
| [38](0038-the-pc-runs-only-what-covers-the-change.md) | The PC runs only what covers the change; no local review | Accepted | 2026-12-11 | |
| [39](0039-a-new-module-image-is-kept-only-once-healthy.md) | A new module image is kept only once it runs healthy | Accepted | 2026-12-11 | |
| [40](0040-releases-are-named-mateuino.md) | Releases and the phone app are named MateUino | Accepted; amended by ADR 42 | 2026-12-11 | |
| [41](0041-the-review-reads-its-rules-from-the-base.md) | The review reads its rules from the base | Accepted | 2026-12-12 | |
| [42](0042-the-module-installs-any-url-safe-tag.md) | The module installs any release tag that is safe in the download URL | Accepted | 2026-12-12 | |
| [43](0043-the-heater-rise-check-is-on.md) | The heater-rise check is on, with a window from the autotune and its own error | Accepted; supersedes ADR 26; amended by ADR 44 | 2026-12-12 | |
| [44](0044-machine-profiles-bring-a-heater-rise-window.md) | Machine profiles bring a heater-rise window until the autotune measures the boiler | Accepted; amends ADR 43 | 2026-12-13 | |
| [45](0045-kimi-is-an-independent-second-review-gate.md) | Kimi is an independent second review gate | Superseded by ADR 46 | 2026-12-13 | |
| [46](0046-the-kimi-review-is-removed.md) | The Kimi review is removed | Accepted; supersedes ADR 45 | 2026-12-13 | |
| [47](0047-a-wide-touch-display-replaces-the-module.md) | A wide touch display replaces the module, laid out in a second EEZ project | Accepted; amends ADRs 10 and 11 | 2026-12-15 | |
| [48](0048-coderabbit-reviews-again-as-an-advisor.md) | CodeRabbit reviews again, as an advisor outside the gate | Superseded by ADR 51 | 2026-12-15 | |
| [49](0049-a-workflow-resolves-merge-conflicts.md) | A workflow resolves pull requests' merge conflicts, or flags them | Accepted | 2026-12-19 | |
| [50](0050-an-optional-boost-warms-the-group-head.md) | An optional boost warms the group head, learned from the heater's duty | Accepted | 2026-12-18 | |
| [51](0051-coderabbit-reviews-every-pull-request.md) | CodeRabbit reviews every pull request, and its threads must be resolved | Accepted; supersedes ADR 48; amended by ADR 52 | 2026-12-23 | |
| [52](0052-the-gate-waits-for-a-running-coderabbit-review.md) | The gate waits for a CodeRabbit review only while it runs | Accepted; amends ADR 51 | 2026-12-23 | |
| [53](0053-no-shot-on-an-overheated-boiler.md) | No shot on an overheated boiler, and cooling goes through the steam wand | Accepted | 2026-12-24 | |
| [54](0054-contributors-agree-to-a-cla.md) | Contributors agree to a CLA on their pull request | Accepted | 2026-12-28 | |
| [55](0055-the-steam-pump-starts-when-the-pressure-drops.md) | In Steam the pump starts when the pressure drops below what the closed boiler holds | Superseded by [ADR 56](0056-the-steam-pump-refills-back-to-the-resting-pressure.md) | 2026-12-30 | |
| [56](0056-the-steam-pump-refills-back-to-the-resting-pressure.md) | In Steam the pump starts when the pressure falls, and refills back to the pressure from before | Superseded by [ADR 58](0058-the-steam-pump-puts-back-what-leaves-while-the-wand-is-open.md) | 2026-12-30 | |
| [57](0057-agents-install-firmware-without-asking.md) | Agents install firmware without asking, and electrical safety at the machine is the owner's | Accepted; supersedes ADR 23, amends ADR 19 | 2026-12-30 | |
| [58](0058-the-steam-pump-puts-back-what-leaves-while-the-wand-is-open.md) | While the wand is open the steam pump puts back what leaves | Accepted; supersedes ADR 56 | 2026-12-30 | |
