# SQ-01 handover: steam refill from an energy budget (parked)

Written 2026-12-09, when the owner parked the side quest and its session ("Steam side quest") was archived. Everything a
cold start needs is here or in the files this page names. The quest's card is
[SQ-01](../SQ-01-steam-refill-estimate.md).

## 1. Where things stand

| | |
|---|---|
| Status | **Parked by the owner (2026-12-09).** Stages 0 and 1 are prepared as tools and pass on simulated boilers. The stage 0 recording on the machine has not been made: the one attempt (section 3) caught no steam. |
| Code | Branch `sq-01-steam-refill` on `origin`, commit `61429b5` (four feature commits and one docs commit). No pull request, and none is wanted until the owner takes it up again. |
| Based on | `4db45c7` (2026-12-07), before the docs moved to `docs/fork/`. |
| Worktree | None. `.claude/worktrees/sq-01-steam-refill` was removed on 2026-12-09. |
| Touches | Stages 0 and 1: tools only, nothing in the firmware. Stages 2 and 3 would change the display firmware (`display-headless-n16r8`) behind a new build flag, and need a task card first. |

## 2. The idea in short

While steaming, the boiler loses water as steam. The steam pump assist puts some back at a fixed rate whenever pressure is
below the cutoff (the owner's settings: 0.4 ml/s, 2 bar). The quest asks whether the firmware can **estimate the water
that has left the boiler** from sensors it already has (boiler temperature, pressure, heater duty, the pump model), by
keeping an energy budget, and refill to match. Gaggiuino does not do this: its pump merely runs while pressure is under
2 bar, which only looks proportional (card section 2.3). The full reasoning, the budget equations, the steam-table
numbers and the risks R1 to R6 are in the card on `master`'s side quest and, in the branch's longer version, in
`side-quests/SQ-01-steam-refill-estimate.md` on the branch.

| Stage | What | State |
|---|---|---|
| 0 | Record a steam session: pump check, an idle run with the wand closed, jug runs on a scale, one partly open run | Tools ready; **recording not made** |
| 1 | Fit the budget offline; done when each fully open run is predicted within 15 % of its jug weight | `fit_budget.mjs` ready; **never run on real data** |
| 2 | Estimator in the display firmware, report only, behind a flag | Not started; needs a T-card |
| 3 | Let the estimate drive the refill after and during steam | Not started; needs the owner at the machine |

Settings read from the machine on 2026-12-09 (VERIFIED): `targetSteamTemp` 155, `temperatureOffset` 8,
`steamPumpPercentage` 4, `steamPumpCutoff` 2, `boilerFillActive` on with `steamFillTime` 1 s, `pumpModelCoeffs`
10.205 and 5.521, `steamPid` 58.397, 1.027, 249.055, machine profile `gaggia-classic` on the Gaggiuino PCB v3. The recorder
writes this list next to every recording.

## 3. The recording attempt of 2026-12-09

The recorder was started at 18:39 (local) with the machine in Brew and ran until 20:39, when its link to the module was
lost for good. `check_recording.mjs` on it reports 7,685 readings, 17 notes, **no steam-mode reading, no jug run, no pump
check** (stage 0 done-when: not met). The machine moved between Brew and Standby, and the recorder lost its link to the
module nine times and got it back eight times (the ninth loss ended the recording); the longest gap was 44 minutes. The cause was not diagnosed. Other sessions installed
test builds on the module that evening, which restarts it, so restarts are the likely cause, UNVERIFIED. The recording
holds nothing useful for the fit and was not kept in the repo.

## 4. What is on the branch

All under `side-quests/SQ-01/` on the branch. Needs Node 22 or later (the PC has v26), no packages.

| File | What |
|---|---|
| `README.md` | The run sheet: what to connect (nothing), what to have to hand (kitchen scale, 1 litre jug, a bowl, about 3 litres of cold water, a towel), why two steam sessions (the assist stops after 10 minutes), why fresh water for each run, the steps, the notes to type (`o`, `c`, `g <grams>`, `p <grams>`). |
| `record_status.mjs` | Listens to `ws://gaggimate.local/ws` (`evt:status`, about 2 readings a second) and writes CSV plus a settings snapshot. Sends nothing to the machine. Reconnects after a link loss and notes it. |
| `check_recording.mjs` | The stage 0 check and its done-when. |
| `fit_budget.mjs` | The stage 1 fit and its done-when. |
| `pump-check-profile.json` | Brew profile for the pump check (Q6): the pump at 0.4 ml/s with a 2 bar limit for 120 s, no portafilter, into a bowl on the scale. About 48 g if the pump model is right. |
| `simulate_session.mjs`, `test_fit.mjs` | A made-up session from a two-store boiler model, and the test that the fit finds what was simulated on eleven boilers (all pass: heater power within 4 %, each fully open run within 6 %, missing water per session within 5 g). DERIVED only: the simulation's constants are guesses. |
| `recording.mjs`, `steam_table.mjs` | Shared code; IAPWS-IF97 steam tables. |

Choices already made in the fit, so they are not redone: sum each run from the wand opening until the boiler has
recovered, not to its closing; fit the heater power to the jug weights and predict each run with the others (leave one
out); take `Q_loss` from steady idle windows and `C` from the windows where the water temperature moves; start the session
sum when the steam process starts; correct the pump's water in steam mode with the pump check, and keep the model's
figure for the 1 s full-power refill after steam. The card's stage 1 text gives the reasons.

Open questions and what is known (card section 6): Q1 heater wattage, no profile carries one, 1360 W is a fine start (the
jug runs set the scale); Q2 boiler water volume, owner; Q3 thermocouple position, owner or the install photos; Q4 mains
voltage, owner; Q5 whether a long steaming session runs low today, owner; Q6 whether the pump delivers 0.4 ml/s, answered
by the pump check.

## 5. Picking it up again

1. **Ask the owner** whether the quest is wanted. It needs them at the machine for about 45 minutes (stage 0) and again for
   stage 3.
2. **Bring the branch to `master`.** A trial merge on 2026-12-09 conflicted only in `docs/fork/side-quests/README.md` and
   in the card (`master` has an older version of it, with this handover's status lines added). Take the branch's card text
   (it is the longer one), keep `master`'s README row and the status lines, and set the status to `in progress`. The tools
   stay at `side-quests/SQ-01/` in the merge. Move that folder to `docs/fork/side-quests/SQ-01/` (this handover is already
   there), then fix every path that names `side-quests/SQ-01/` in the tools' headers, the run sheet and the card. The run
   sheet also names the old worktree folder as the place to run from: change that to the checkout's root.
3. **Land it through a pull request** as a docs and tools change (AGENTS.md, Git workflow). It touches no firmware. `doc-refs` follows the
   relative links of the docs, so run `python scripts/ci/check_doc_refs.py` before pushing.
4. **Run the tests first:** `node docs/fork/side-quests/SQ-01/test_fit.mjs` after the move (eleven cases).
5. **Record.** Check the machine is reachable (`python scripts/bench/gm.py status`), then follow the run sheet. Keep the
   recording and its settings file out of the repo unless the owner wants them in; they hold sensor readings only. Do not
   start a recording while another session is installing builds on the module: that is the likely reason the 2026-12-09
   attempt was lost. Run `check_recording.mjs`, then `fit_budget.mjs`.
6. **If the fit misses its 15 %,** fix what the real data shows (the card's stage 1 says what was assumed). If it cannot be
   made to hold, record why in the card and set it to `dropped`.
7. **Stage 2 needs a T-card first** (`python scripts/docs/index.py next-card`), the estimator behind a new `GM_*` flag, no
   web UI change, and the stock binaries unchanged. Safety rules stay: the 10-minute steam limit, the boiler cut-offs and
   the link-loss stop are not touched (AGENTS.md hard rule 1).

## 6. The session

The archived session "Steam side quest" wrote the card, the tools and the 2026-12-07 and 2026-12-08 results, and started the
2026-12-09 recorder. Its conclusions are in the branch's card and in this file; there is no need to reopen it.
