# 22. One file per ledger entry and card

- **Status:** Superseded by [ADR 27](0027-work-is-tracked-in-github-issues.md) and [ADR 29](0029-docs-with-standard-names.md)
- **Date:** 2026-12-09
- **Decided by:** Owner (decided), Assistant (did, T-74)
- **Was:** D-T74-1 in the ledger

## Context

Every pull request added its ledger row at the end of the same LEDGER.md table and its card at the end of TASKS.md, so
any two open pull requests conflicted. On 2026-12-09 pull requests 21, 28 and 34 inserted rows at the same LEDGER.md
line with three different IDs, and their HANDOVER.md and TASKS.md edits overlapped too. Each conflict costs a merge from
`master`, a push, and another CI and review round. A count by another session the same day: 28 of 32 merges of `master`
into pull-request branches had conflicted (LEDGER.md 14, TASKS.md 10, HANDOVER.md 5, RELEASES.md 2, AGENTS.md 2), and 18
of the 28 would have merged cleanly without the newly added entries.

Three other ways were rejected:

- `merge=union` in `.gitattributes`. It keeps both sides of a clash without a marker, which is dangerous for rows that get
  edited, and GitHub's server-side merge ignores it (a probe the same day: the merges API answered 409 where a local merge
  was clean).
- A merge queue, which needs a repository owned by an organisation.
- Claiming the next number from `master` and the open pull requests, which still conflicts at the end of the shared tables.

## Decision

**Each ledger entry and each card is a file of its own, and a new ledger ID is numbered within its card.** Facts, risks,
decisions and questions live in `fork/docs/ledger/<ID>.md`, cards in `fork/docs/tasks/<ID>.md`. LEDGER.md and TASKS.md
keep everything else and define no entries; CI's `doc-refs` job enforces both. A fact, risk, decision or question that
card T-NN adds is `L-TNN-1`, `L-TNN-2` and so on (likewise `R-`, `D-`, `Q-`), so two sessions never pick the same
number; IDs from before stay. A session without a card adds one first. Cards keep the shared `T-` counter: two pull
requests can still create the same card number, and the second to merge gets a conflict on that file and renumbers. The
owner chose this over numbering every new ID by its pull request.

## Consequences

HANDOVER.md's status sections were left to T-67. The folders sit under `fork/docs/` because T-40 moved the fork's docs
there next, and the owner asked for them there so that the files would move once. It was superseded in two parts within
a day: [ADR 27](0027-work-is-tracked-in-github-issues.md) (2026-12-09) moved the cards and questions into GitHub Issues,
and [ADR 29](0029-docs-with-standard-names.md) (2026-12-10) split the ledger into docs with standard names. The old IDs resolve through
[id-map.md](../id-map.md) and [ISSUES.md](../ISSUES.md).
