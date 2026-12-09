# TASKS: one card per agent session

The work queue for the drop-in software swap (PLAN.md). Each card is sized for one agent
session: the owner starts a session with **"Do T-NN from TASKS.md"** and the agent does that
card and nothing else. Cards marked **owner at the machine** are run by the agent with the
owner doing the physical steps (plugging USB, pressing buttons, reading markings) and the
agent doing everything on the PC (commands, logs, records).

As of 2026-12-07.

## Protocol for the agent

1. Read [HANDOVER.md](HANDOVER.md), then your card, then the files the card lists. Do not
   read the shelved branches.
2. Check the card's **Depends on** in the table below. If a dependency is not `done`, stop
   and tell the owner.
3. Set the card's status to `in progress` in the table.
4. Work on a branch cut from `origin/master`, in a session worktree or in the main checkout. The card lands as one
   pull request, never as a commit on `master` ([AGENTS.md](AGENTS.md), Git workflow).
5. Stay inside the card. If you find other work, add it as a new card at the end of this file
   with status `proposed` instead of doing it.
6. Standing rules (PLAN section 3): no hardware or cable changes; no web UI updates except as
   PLAN section 3 rule 4 allows; do not
   weaken the thermal-runaway shutoff or the 20 s link-loss stop; no mains work without the
   owner and the PLAN section 3 setup; keep firmware changes behind build flags or in
   `ports/stm32`; never push to `upstream`; push your branch and open the pull request without asking, but
   never push `master`; tags, releases and flashing only when the owner asks.
7. Builds: `python -m platformio run -e <env>` with `PYTHONUTF8=1`. After any firmware change,
   rebuild `controller-stm32-blackpill`, `display-headless-n16r8` and the stock `controller`.
   The stock `controller` stays identical to the pull request's base, or the pull request says why
   (AGENTS.md, hard rule 3). Test on the PC first, as
   [AGENTS.md](AGENTS.md) (Testing) says: the simulator for the module, host tests for the controller.
8. When **Done when** holds: set the card to `done` with a dated one-line result under it;
   record new facts in LEDGER.md with a status (VERIFIED, DERIVED, UNVERIFIED, BENCH) and
   update the risks and questions the card touches; tick the PLAN.md items; update
   HANDOVER.md section 2 if builds, sizes or branches changed. Then commit (conventional
   message), push the branch, open the pull request with auto-merge on and see it through review
   until it is merged (AGENTS.md, Git workflow).
9. If you are blocked on something only the owner can do or decide, write it under the card
   as `Blocked:` and ask.

## Queue

@@QUEUE@@

T-01, T-02, T-04, T-09 and T-10 touch different files and can run in parallel. T-04 to T-07
all touch the STM32 start-up code: run them one after another.

## Cards

## SQ-06: code at upstream's bar (T-38 to T-54)

The plan, the owner's decisions and the rules every card follows are in
[side-quests/SQ-06-upstream-grade-code.md](side-quests/SQ-06-upstream-grade-code.md), sections 3 and 4. Read them first.
"Decision N" below means row N of its section 3 table. Each card is one PR. From T-39 on, cards land through the gate that
T-39 builds, not through the local ff-only merge.
