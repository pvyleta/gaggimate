# Ledger entries

One file per fact (`L-`), risk (`R-`) or decision (`D-`), named by its ID. The questions (`Q-`) moved to GitHub Issues
([ISSUES.md](../ISSUES.md)). How to read them, the status
words and the sections are in [LEDGER.md](../LEDGER.md). List them with:

```bash
python fork/scripts/docs/index.py ledger                 # all, shortened
python fork/scripts/docs/index.py ledger --kind D        # the decisions
python fork/scripts/docs/index.py ledger --section 6     # the facts of LEDGER.md section 6
```

## A new entry

**None for now.** The ledger is being split into decision records and reference docs
([#207](https://github.com/pvyleta/gaggimate/issues/207)); until then a new fact or decision goes in the closing comment
of the issue you work on. Change an existing entry in its own file. The format below is how the existing entries read.

A fact:

```markdown
# L-T74-1

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (build), BENCH (behaviour)

**One sentence that says what is true (T-74, 2026-12-09).** The detail.

**Source:** `path/in/repo.cpp:123`, a pinned commit, or the log it was read from.
```

The **Section** is the number and title of a section of LEDGER.md; the number alone is enough for the listing.

A risk has `- **Severity:**` and `- **Status:**`, then the risk, then `**Mitigation:** ...`. A decision has
`- **Date:**`, `- **By:**` and `- **State:**` (all three required), then the decision. A question is the question, then
`**Why it matters:** ...`; strike it through (`~~...~~`) and add the answer when it is closed.

CI's `doc-refs` job fails when a file here is not named by an `L-`, `R-`, `D-` or `Q-` ID or its first heading names
another ID, and when an entry lacks a field the listing needs.
