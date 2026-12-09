# TASKS: one card per agent session

The work queue for the drop-in software swap (PLAN.md). Each card is sized for one agent
session: the owner starts a session with **"Do T-NN from TASKS.md"** and the agent does that
card and nothing else. The card is the file `docs/fork/tasks/T-NN.md`; this file holds the protocol. Cards marked **owner at the machine** are run by the agent with the
owner doing the physical steps (plugging USB, pressing buttons, reading markings) and the
agent doing everything on the PC (commands, logs, records).

As of 2026-12-07.

## Protocol for the agent

1. Read [HANDOVER.md](HANDOVER.md), then your card, then the files the card lists. Do not
   read the shelved branches.
2. Check the card's **Depends on**: `python scripts/docs/index.py tasks` shows every card's status. If a
   dependency is not `done`, stop and tell the owner.
3. Set the **Status** field in your card's file to `in progress`.
4. Work on a branch cut from `origin/master`, in a session worktree or in the main checkout. The card lands as one
   pull request, never as a commit on `master` ([AGENTS.md](AGENTS.md), Git workflow).
5. Stay inside the card. If you find other work, add it as a new card with **Status** `proposed` instead of
   doing it: a new file `docs/fork/tasks/T-NN.md` with the next free number (`python scripts/docs/index.py next-card`,
   [docs/fork/tasks/README.md](docs/fork/tasks/README.md) shows the format).
6. Standing rules (PLAN section 3): no hardware or cable changes; no web UI updates except as
   PLAN section 3 rule 4 allows; do not
   weaken the boiler temperature cut-offs (over 170 C, sensor errors, heater not warming the
   boiler) or the 20 s link-loss stop; no mains work without the
   owner and the PLAN section 3 setup; keep firmware changes behind build flags or in
   `ports/stm32`; never push to `upstream`; push your branch and open the pull request without asking, but
   never push `master`; tags, releases and flashing only when the owner asks.
7. Builds: `python -m platformio run -e <env>` with `PYTHONUTF8=1`. After any firmware change,
   rebuild `controller-stm32-blackpill`, `display-headless-n16r8` and the stock `controller`.
   The stock `controller` stays identical to the pull request's base, or the pull request says why
   (AGENTS.md, hard rule 3). Test on the PC first, as
   [AGENTS.md](AGENTS.md) (Testing) says: the simulator for the module, host tests for the controller.
8. When **Done when** holds: set the card's **Status** to `done` with a dated one-line result in the card;
   record each new fact, risk, decision or question as a file of its own in `docs/fork/ledger/`, numbered within your
   card (`L-T<NN>-1`, `L-T<NN>-2`, `D-T<NN>-1`; [docs/fork/ledger/README.md](docs/fork/ledger/README.md)), facts with a status
   (VERIFIED, DERIVED, UNVERIFIED, BENCH); update the risks and questions the card touches in their own files;
   do not add rows to LEDGER.md or cards to this file; tick the PLAN.md items; update
   HANDOVER.md section 2 if builds, sizes or branches changed. Then commit (conventional
   message), push the branch, open the pull request with auto-merge on and see it through review
   until it is merged (AGENTS.md, Git workflow).
9. If you are blocked on something only the owner can do or decide, write it under the card
   as `Blocked:` and ask.

## Queue

Each card is a file in [docs/fork/tasks/](docs/fork/tasks/), named by its ID, with **Status**, **Who** and **Depends on** at the top.
Pull requests that each add or change their own card no longer conflict (D-T74-1). Print the queue with:

```bash
python scripts/docs/index.py tasks                    # every card
python scripts/docs/index.py tasks --status open      # or proposed, done, ...
```

T-01, T-02, T-04, T-09 and T-10 touch different files and can run in parallel. T-04 to T-07
all touch the STM32 start-up code: run them one after another.

## SQ-06: code at upstream's bar (T-38 to T-54)

The plan, the owner's decisions and the rules every card follows are in
[side-quests/SQ-06-upstream-grade-code.md](side-quests/SQ-06-upstream-grade-code.md), sections 3 and 4. Read them first.
"Decision N" in those cards (`docs/fork/tasks/T-38.md` to `docs/fork/tasks/T-54.md`) means row N of its section 3 table. Each card is one PR. From T-39 on, cards land through the gate that
T-39 builds, not through the local ff-only merge.
