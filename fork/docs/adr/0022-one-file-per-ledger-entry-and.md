# 22. One file per ledger entry and card

- **Status:** Superseded by [ADR 27](0027-work-is-tracked-in-github-issues.md) and [ADR 29](0029-docs-with-standard-names.md)
- **Date:** 2026-12-09
- **Decided by:** Owner (decided), Assistant (did, T-74)
- **Was:** D-T74-1 in the ledger (state: Decided)

## Decision

**Each ledger entry and each card is a file of its own, and a new ledger ID is numbered within its card.** Facts, risks,
decisions and questions live in `fork/docs/ledger/<ID>.md`, cards in `fork/docs/tasks/<ID>.md`. LEDGER.md and TASKS.md keep everything else
and define no entries; CI's `doc-refs` job enforces both. A fact, risk, decision or question that card T-NN adds is
`L-TNN-1`, `L-TNN-2` and so on (likewise `R-`, `D-`, `Q-`), so two sessions never pick the same number; IDs from before
stay. A session without a card adds one first. Cards keep the shared `T-` counter: two pull requests can still create the
same card number, and the second to merge gets a conflict on that file and renumbers. The owner chose this over numbering
every new ID by its pull request.

Why: every pull request added its ledger row at the end of the same LEDGER.md table and its card at the end of TASKS.md,
so any two open pull requests conflicted. On 2026-12-09 pull requests 21, 28 and 34 inserted rows at the same LEDGER.md
line with three different IDs, and their HANDOVER.md and TASKS.md edits overlapped too. Each conflict costs a merge from
`master`, a push, and another CI and review round. A count by another session the same day: 28 of 32 merges of
`master` into pull-request branches had conflicted (LEDGER.md 14, TASKS.md 10, HANDOVER.md 5, RELEASES.md 2, AGENTS.md
2), and 18 of the 28 would have merged cleanly without the newly added entries. Rejected: `merge=union` in `.gitattributes`, which keeps both sides of
a clash without a marker (dangerous for rows that get edited) and which GitHub's server-side merge ignores (a probe
the same day: the merges API answered 409 where a local merge was clean); a merge queue, which needs a repository owned
by an organisation; claiming the
next number from `master` and the open pull requests, which still conflicts at the end of the shared tables.
HANDOVER.md's status sections are left to T-67. The folders sit under `fork/docs/` because T-40 moves the fork's docs
there next; the owner asked for them there so the files move once.
