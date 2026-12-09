# SQ-06: Code at upstream's bar, through an agentic PR pipeline

| | |
|---|---|
| Status | in progress |
| Opened | 2026-12-08 |
| Owner at the machine | stage 5 only (T-54: bench off mains, bootloader over the ST-Link); the owner at the PC for four browser steps in T-39 |
| Touches | firmware (`controller-stm32-blackpill*`, `stm32-bootloader`, `display-headless-n16r8`, the fork's lines in upstream's files), CI and repo settings, docs |

## 1. The question

The owner (2026-12-08): an earlier session warned that the controller shim has "ugly parts" a maintainer would object to.
The owner wants the fork's code "on par with the upstream quality expectations, regardless if it will or will not be
accepted". First a full agentic development environment: PRs, CodeRabbit and the other tools upstream uses, CI. Then the
cleanup sliced into cards that sessions run one by one without further questions.

Not a goal: sending anything upstream. D-11 stands.

## 2. What we know

- **Upstream's PR checks** (VERIFIED, `gh pr view 1095 -R jniebuhr/gaggimate` and upstream's PR list, 2026-12-08): cla-bot,
  CodeRabbit (no `.coderabbit.yaml` in upstream's root, so its default "chill" profile), a SonarQube Cloud quality gate
  (`.sonarlint/connectedMode.json`), GitHub Advanced Security (CodeQL), and `check.yml` (`pio check` with cppcheck,
  `--fail-on-defect=medium` on `controller`, non-blocking on `display`).
- **The fork** (VERIFIED, `gh api`, 2026-12-08): Actions off since T-16, no branch protection, auto-merge not allowed,
  `origin/master` at `86e934a`, 21 commits behind the local `master`.
- **The fork's diff** against upstream `459b16f` (VERIFIED, `git diff --stat`): 96 files and about 9,500 added lines under
  `lib/`, `src/`, `ports/`, `scripts/`, `test/` and `platformio.ini`.
- **Version stamps** (VERIFIED, `scripts/auto_firmware_version.py`): every build writes the commit and the build time into
  `src/version.h`, so two builds of the same code never match byte for byte. Comparing images needs a pinned stamp (T-38).
- **Two read-only reviews** (DERIVED, 2026-12-08, this quest's planning session: the code read against upstream's own files,
  clang-format 20.1.8 and cppcheck 2.22 run on it, nothing built). Their themes, highest reviewer impact first:
  1. **Comments.** About 160 private doc IDs (`L-`, `T-`, `SQ-`, "STM32-PORT.md 13.6") in about 50 files. Comment lines are
     16 % of the port's code against upstream's 5 %. File headers run 20 to 25 lines and tell history ("until T-15 the
     vectors..."). Nine comments still say "untested on hardware". `Update.h` and `GitHubOTA.h:16` still say the BlackPill
     is flashed over USB.
  2. **#ifdefs in upstream's files.** About 60 `#if GM_*` lines. Code arranged to keep the stock binary byte-identical:
     methods parked at the end of a class or file, `UartOtaReceiver` declared twice, accessors and `CHANNEL_LOG` that exist
     only under a flag. The same watchdog-mark block pasted into five places.
  3. **Shim hacks.** `class mutex` added to `namespace std` (undefined behaviour). `xTaskCreate` and `Wire1` replaced by
     macros. `portENTER_CRITICAL(mux)` ignores its argument. `configMINIMAL_STACK_SIZE` and `Error_Handler` redefined. 33
     hand-listed vector aliases. Symbols renamed with `-D` in `scripts/stm32_sources.py`.
  4. **Test and diagnostic code in production.** Fault injection spread over three files and three flags. A diagnostics
     branch inside the watchdog mark `gm_task_alive`.
  5. **Library scope.** About 670 of the 2,650 lines in `ports/stm32/stm32_compat` are shims. The rest is the fork's runtime
     and the bootloader and update logic, in header-only files of up to 375 lines, reached through `../../../../lib/...`.
  6. **Duplication.** The task label list twice, little-endian packing five times, the flash unlock three times, reset flags
     twice, the backup-domain unlock twice, the output pin table twice. `ControllerSlots` copies upstream's
     `UartOtaSender`. The slot header layout exists in C++ and in two Python scripts.
  7. **Magic numbers.** Task stack sizes and priorities are literals in five files.
  8. **Silent stubs and smells.**
     - `esp_timer` ignores the dispatch method, never frees a deleted timer, and cannot retry after a failed start.
     - `Preferences` reports success but stores nothing. `heap_caps_get_largest_free_block` returns the total free heap.
     - `ControllerLog` reports success after a failed allocation.
     - `volatile` is used where atomics are meant.
     - One `enum Reason` reuses 1 to 7 across unrelated meanings.
  9. **Static analysis.** Four cppcheck `uninitMemberVar`, style hits, and the bootloader's `comparePointers` and
     `danglingLifetime`. Several functions are likely over Sonar's cognitive-complexity limit.
  10. **Formatting.** Six fork-added source files and five test suites are not clang-formatted. Two upstream files have
      unformatted changed lines.
  11. **Build configuration.** Three routes to the shim's headers, a hard-coded `.pio/libdeps` path, slot envs that repeat
      whole flag blocks, and source selection by path substring.
- **Worth keeping**, according to both reviews:
  - The fail-safe's design: flash tables, no heap or kernel, BSRR then OTYPER then MODER, a private fault stack.
  - The lock-free watchdog marks and the tests of their margins.
  - The `static_assert`s on layouts.
  - Pure logic with Unity suites, and `test_frozen_link`.

## 3. Decisions (owner, 2026-12-08)

Recorded in LEDGER.md as D-15 (the pipeline) and D-16 (the code).

| # | Question | Decision |
|---|---|---|
| 1 | End goal | The fork at upstream's bar. It passes the bots upstream uses plus a maintainer-style review. Nothing is prepared for upstream. |
| 2 | Workflow | Every change goes through a PR on the fork, docs included. Agents push branches and open PRs without asking each time. |
| 3 | Merging | GitHub auto-merge (squash) once the required checks and CodeRabbit pass. Flashing, tags and releases stay with the owner. |
| 4 | Tools | CodeRabbit (see 14), SonarQube Cloud, CodeQL, and the Claude GitHub Action, which acts only on the owner's `@claude` and signs in with a subscription token. |
| 5 | Stock binary | The stock `controller` must stay identical to the PR's base unless the PR carries the label `stock-binary-changed` and says why. This replaces "byte-identical always", the fork's own rule, which upstream never asked for. |
| 6 | #ifdefs in upstream's files | One no-op hook header for the watchdog marks, each mark at exactly the same place. ESP32 API differences move into the shim. The controller log and the slot updater become display Plugins. Protocol constants and accessors become unconditional. |
| 7 | Naming | Upstream's style: PascalCase classes, camelCase methods, `_member`, UPPER_SNAKE constants. `extern "C"` only where C linkage is needed. |
| 8 | Bootloader | Full cleanup, reflashed over the ST-Link at the final bench. |
| 9 | Comments and docs | No dead references. The fork's docs move to `docs/fork/`. Comments explain why in their own words and may name the fork's IDs as pointers; the helpful ones stay (amended 2026-12-08, LEDGER D-18). A CI check (`doc-refs`) rejects an ID the docs do not define. |
| 10 | Test hooks | Fault injection goes in one source file and a separate `-faulttest` env. Diagnostics and the remote log stay on as features, kept out of the watchdog mark path. |
| 11 | Layout | Three port libraries. `ports/stm32/compat`: the shims. `ports/stm32/runtime`: fail-safe, watchdog, diagnostics, post-mortem, remote log and slots. `ports/stm32/boot`: logic shared by the bootloader, the controller and the tests. Header-only files over about 100 lines are split into .h and .cpp. |
| 12 | Checks on hardware | A simulator check after each stage, once the owner's simulator work is on `master`. One bench at the end (T-54). |
| 13 | Running it | One session per card, started by an orchestrating session. Opus for cards that restructure safety-relevant code, Sonnet for mechanical cards. |
| 14 | CodeRabbit | Upstream's chill profile, plus path instructions that make it strict on the fail-safe, watchdog, heater, link-loss and bootloader code. |

## 4. Stages

| Stage | Cards | Model | Ends with |
|---|---|---|---|
| 0. Pipeline | T-38 CI, T-39 reviewers and merge gate | Sonnet, Sonnet | A docs PR that merges by itself and a failing PR that stays blocked |
| 1. Docs and hygiene | T-40 docs move, T-41 comments, T-42 format and warnings | Sonnet x3 | Simulator check |
| 2. Structure | T-43 three libraries, T-44 naming, T-45 constants and local duplicates | Opus, Opus, Sonnet | Simulator check |
| 3. Shim and boundaries | T-46 shim hacks, T-47 stubs, T-48 test hooks, T-49 #ifdefs, T-50 display side; T-51 bootloader | Opus, Sonnet, Opus, Opus, Opus; Opus | Simulator check |
| 4. Build and tooling | T-52 build configuration, T-53 scripts and tests | Sonnet, Sonnet | Simulator check |
| 5. Close | T-54 strict gates, whole-fork review, bench | Opus | Bench passed, quest done |

Cards run one at a time in the order above, because most of them touch the same files. T-51 touches only the bootloader
and `ports/stm32/boot`, so it may run beside T-46 to T-49. T-50 also waits for T-35, which changes the same display files.

### Rules for every card of this quest

1. **Behaviour stays the same** unless the card says otherwise. Never change any of these:
   - the fail-safe and the order in which it drives the outputs off;
   - the task watchdog's mark positions and timeouts;
   - the thermal-runaway shutoff and the 20 s link-loss stop;
   - the slot confirm and the idle gate;
   - the frozen J1 format (`test_frozen_link`).
2. **One card, one PR**, squash-merged, on a branch `sq06/t-NN-short-name`. The description follows the PR template:
   - what changed;
   - what was checked: built, host-tested, simulator, or on the machine (hard rule 7);
   - the safety impact.
3. **Evidence in the PR:**
   - Comment-only and format-only cards: the controller, slot and bootloader images are identical to the base with a
     pinned stamp (`scripts/ci/compare_images.sh`, T-38). If one differs, name the cause of each difference, for example
     a `__LINE__` constant.
   - Other cards: flash and RAM of every STM32 env before and after, and the host tests that cover the code that moved.
   - The stock `controller` is unchanged, or the PR has the `stock-binary-changed` label and a one-line reason.
4. **Fix or answer every review comment** (the Claude review's since D-21, CodeRabbit's before). If a suggestion would weaken a safety path, decline it in the thread with
   a reason.
5. **Docs that name something you renamed or moved** are updated in the same PR. An ID in code must exist in the docs (decision 9).
6. **Work found outside the card** becomes a `proposed` card (a new file in `docs/fork/tasks/`), as the TASKS protocol says.
7. **The owner keeps the last benched build on the machine** (`8edc163`) until T-54. A card never flashes anything.

### Orchestration

The orchestrating session runs each card in a fresh session, starting it with "Do T-NN from TASKS.md" and the model
from the table above. It then:

1. waits for the PR to merge;
2. checks `master`;
3. starts the next card.

At the end of each stage it runs the simulator check, if the simulator is on `master`, and writes the result in the log
below. A card blocked on the owner says so under the card and in its PR.

## 5. Risks and limits

- **Missed regressions.** Restructuring the fail-safe, the watchdog or the shim can change timing or link order without
  failing a host test. The mitigations, from cheapest to last:
  - the rules above;
  - image comparison for mechanical cards;
  - `arm-none-eabi-nm` checks for strong handlers after renames;
  - the simulator after each stage;
  - the bench at the end.
- **The gate itself.** Auto-merge merges whatever passes the gate, so the gate is only as good as its required checks. T-39
  proves it with a PR that must stay blocked.
- **Collisions with other sessions:**
  - Moving the docs (T-40) collides with any session that edits them at the same time. Run it when no other session or
    PR has unmerged doc edits.
  - Sessions started before T-39 lands still follow the old flow and land on the local `master`. T-39 sends such commits
    through a PR.
- **Bootloader mismatch.** T-51's bootloader reaches the board only when T-54 reflashes it. Until then the repo's
  bootloader and the board's differ, so the J1 format must stay identical for the module to work with either.

## 6. Open questions

- Q1. What does the simulator check, and how is it run? The owner's parallel session on a hardware simulator answers this
  when it lands on `master`.
- Q2. Can CodeRabbit's approval count as a required approval on the fork? **Yes** (T-39, 2026-12-08, VERIFIED: GitHub
  reported `reviewDecision: APPROVED` on PR 5, and PR 4 merged the moment CodeRabbit approved it). The ruleset requires
  one approval.

## 7. Log

- 2026-12-08: planned. Two read-only reviews (section 2), then the owner's decisions (section 3), cards T-38 to T-54 in
  TASKS.md. T-16 is folded into T-38.
- 2026-12-08: T-38 done (L-175): fork CI and `scripts/ci/compare_images.sh`. Report-only findings at the start:
  clang-format would rewrite 12 of the 82 C/C++ files the fork added; 170 lines in 84 files name a private ID; cppcheck
  over the 54 controller-side files the fork added finds 4 high, 5 medium and 21 low. CodeQL's 6 open alerts on `master`
  are all in upstream's files.
- 2026-12-08: T-39 done (L-183): the merge gate is on and was tried with PRs 4 to 6. **Baselines**, for T-54 to compare
  against:
  - SonarQube Cloud, `master` at `7c60946` (VERIFIED, its API): 91,160 lines of code, 169 open issues, duplication 0.8 %,
    no security hotspots; ratings reliability E, security D, maintainability A. In the files the fork added: 63 issues
    (1 bug, 26 vulnerabilities, 36 code smells; 1 blocker, 4 critical, 55 major, 3 minor), 33 of them one rule,
    `cpp:S8417` (an explicit `memory_order_seq_cst`). In upstream files the fork changed: 2 issues (2 bugs; 2 major). In
    untouched upstream files: 104 (42 bugs, 12 vulnerabilities, 50 code smells; 2 blocker, 1 critical, 75 major,
    26 minor).
  - CodeRabbit, chill profile (VERIFIED, its reviews of [PR 13](https://github.com/pvyleta/gaggimate/pull/13),
    [14](https://github.com/pvyleta/gaggimate/pull/14), [16](https://github.com/pvyleta/gaggimate/pull/16) and
    [17](https://github.com/pvyleta/gaggimate/pull/17)). One review of the whole fork failed twice while publishing
    (18 and 25 minutes), and a merge into `master` cancels a review of the standing draft, so the fork's code at `cd20542`
    was reviewed in four parts, without Markdown. Findings, as critical / major / minor / trivial / nitpick:
    `ports/` 1 / 4 / 14 / 0 / 4; `lib/`, `src/controller` and the bootloader 0 / 1 / 9 / 1 / 4; display, web, tests and
    `platformio.ini` 1 / 12 / 12 / 0 / 7; scripts, CI and the BlackPill sim 0 / 15 / 29 / 0 / 7. Total 2 / 32 / 64 / 1 / 22,
    121 findings. The display part's critical and at least 11 of the majors exist only because a part cannot see the other
    parts' files. The rest are CodeRabbit's claims, not checked here (T-58). To compare later, split the same way:
    `ports`; `lib src/controller src/stm32_bootloader`; `src/display web sim test platformio.ini`; `scripts .github
    sim-stm32 sonar-project.properties .claude .gitignore .gitattributes`; each with `.coderabbit.yaml` and `AGENTS.md`.
  - Rule 7 of section 4 names `8edc163` on the machine. SQ-05 has since put `v1.10.0-gaggifree1` on both boards (L-180).
- 2026-12-08: T-58 done (L-187): the 22 critical and major findings of T-39's baseline checked against the code. 16 real
  and fixed in PRs 23, 25, 26, 27 and 29, 5 wrong or without effect, 1 fixed in part (its rest went away with T-60, PR 21). The
  critical one was real: an update while the newest controller image ran on trial could erase the last confirmed slot.
  Bootloader v3 (prepared) waits for T-54's flash; until then the module's guard covers the case, once the next module
  release is installed (the module on the machine, `v1.10.0-gaggifree1`, predates it). VERIFIED by code reading, builds
  and host tests; nothing was run on the board.
- 2026-12-09: T-40 done: the fork's docs and the side quests are in `docs/fork/`, and `doc-refs` follows the relative links
  of the fork's own Markdown files, so a link to an old place fails CI. The comments that name a doc by its file name
  are left to T-41. The review's own files (`.github/claude-review/rules.md`, `claude-review.yml`) got their paths in a
  separate pull request, which the owner merges. DERIVED: docs only; checked by `doc-refs`, its tests and
  `scripts/docs/index.py check`.
- 2026-12-09: T-41 done (PRs 71, 72, 73): the comments of the fork's C/C++, Python and shell files and of `platformio.ini`
  explain why and no longer tell history, and the stale claims are fixed (the card has the list). All nine images that
  `scripts/ci/compare_images.sh` builds are identical to the base. VERIFIED by that comparison and by a script that compares
  every changed file without its comments; nothing was run on the board. Lesson for T-42 and later cards: an edit in a
  file that the stock `controller` compiles must keep every line where it is, or the image changes (`__LINE__` in the log calls).
- 2026-12-09: T-42 done: the fork's C/C++ is clang-format 20.1.8 clean, the cppcheck findings of medium and high severity on the
  STM32 env are fixed, and the `format` and `cppcheck` jobs block (the card has the findings and the image sizes). The stock
  `controller` is identical to the base; the STM32 controller images shrink by 36 bytes (two start-up constructors are gone) and
  the bootloader's code by 56 bytes. VERIFIED by `scripts/ci/compare_images.sh`, 506 host tests and the 14 BlackPill sim suites;
  nothing was run on the board.
- 2026-12-09: stage 1 closed. Fork CI on `master` at `0fd9be5` (T-42's merge) passed in full, the now-blocking `format` and
  `cppcheck` jobs and both simulator suites included: `sim` (the display firmware's black-box tests) and `stm32-sim` (the
  BlackPill's Robot tests). VERIFIED, GitHub Actions run 48396234344.
