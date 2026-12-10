# Architecture decision records

One file per decision, numbered. A rejected or superseded decision stays, with its status, so the reasons are not lost. Numbers 1 to 26 were the former ledger's D- entries, numbers kept; each says which.

| ADR | Decision | Status | Date | Was |
|---|---|---|---|---|
| [1](0001-target-board-the-socketed-blackpill-gaggiuino.md) | Target board: the socketed-BlackPill Gaggiuino PCB v3 | Accepted | 2026-12-05 | D-01 |
| [6](0006-fork-jniebuhr-gaggimate-on-github.md) | Fork jniebuhr/gaggimate on GitHub | Accepted | 2026-12-05 | D-06 |
| [7](0007-patch-adsadc-for-the-ads1015-behind.md) | Patch ADSAdc for the ADS1015 behind a build flag | Accepted | 2026-12-05 | D-07 |
| [8](0008-skip-board-detection-in-the-gaggiuino.md) | Skip board detection in the Gaggiuino V3 build | Accepted; amended by ADR 30 | 2026-12-05 | D-08 |
| [10](0010-display-the-owner-generic-esp32-s3.md) | Display: the owner's generic ESP32-S3 N16R8 module | Accepted | 2026-12-05 | D-10 |
| [11](0011-goal-a-drop-in-software-swap.md) | Goal: a drop-in software swap on unchanged hardware | Accepted | 2026-12-06 | D-11 |
| [12](0012-weight-targets-without-a-scale-upstream.md) | Weight targets without a scale: upstream's virtual scale | Accepted | 2026-12-06 | D-12 |
| [13](0013-the-work-lives-on-the-fork.md) | The work lives on the fork's master | Accepted | 2026-12-07 | D-13 |
| [14](0014-no-tags-and-no-releases-builds.md) | No tags and no releases; builds named by their commit | Superseded by ADR 17 | 2026-12-07 | D-14 |
| [15](0015-changes-land-through-pull-requests.md) | Changes land through pull requests | Accepted | 2026-12-08 | D-15 |
| [16](0016-the-fork-code-at-upstream-bar.md) | The fork's code at upstream's bar, not sent upstream | Accepted; amended by ADR 18 | 2026-12-08 | D-16 |
| [17](0017-the-module-updates-over-wi-fi.md) | The module updates over Wi-Fi from the fork's releases | Accepted | 2026-12-08 | D-17 |
| [18](0018-helpful-ids-stay-in-code-comments.md) | Helpful IDs stay in code comments | Accepted | 2026-12-08 | D-18 |
| [19](0019-no-nightly-agents-publish-and-install.md) | No nightly; agents publish and install test builds | Accepted | 2026-12-08 | D-19 |
| [20](0020-merge-commits-allowed-for-upstream-merges.md) | Merge commits allowed for upstream merges | Accepted | 2026-12-08 | D-20 |
| [21](0021-a-claude-review-replaces-coderabbit-in.md) | A Claude review replaces CodeRabbit in the merge gate | Accepted | 2026-12-09 | D-21 |
| [22](0022-one-file-per-ledger-entry-and.md) | One file per ledger entry and card | Superseded by ADR 27 and ADR 29 | 2026-12-09 | D-T74-1 |
| [23](0023-what-an-agent-may-install-without.md) | What an agent may install without asking | Accepted | 2026-12-09 | D-T80-1 |
| [24](0024-the-standby-timeout-caps-a-steam.md) | The standby timeout caps a steam rocker left on | Accepted | 2026-12-09 | D-T82-1 |
| [25](0025-ci-runs-the-blackpill-sim-robot.md) | CI runs the BlackPill sim's Robot tests | Accepted | 2026-12-09 | D-T87-1 |
| [26](0026-the-heater-rise-check-is-off.md) | The heater-rise check is off and shelved | Accepted | 2026-12-09 | D-T95-1 |
| [27](0027-work-is-tracked-in-github-issues.md) | Work is tracked in GitHub Issues | Accepted | 2026-12-09 | |
| [28](0028-the-fork-own-files-live-under-fork.md) | The fork's own files live under fork/ | Accepted | 2026-12-09 | |
| [29](0029-docs-with-standard-names.md) | Docs with standard names; the ledger split up | Accepted | 2026-12-10 | |
| [30](0030-remove-the-boot-time-hardware-check.md) | The boot-time hardware check goes (to be done in #238) | Accepted | 2026-12-10 | |
| [33](0033-the-claude-review-runs-on-opus-and-is-terse.md) | The Claude review runs on Opus and is terse | Accepted | 2026-12-10 | |
