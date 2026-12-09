# Task cards

One file per card, named by its ID. The protocol every agent follows is in [TASKS.md](../../../TASKS.md). Print the queue with:

```bash
python scripts/docs/index.py tasks                    # every card, by ID
python scripts/docs/index.py tasks --status proposed  # cards whose status starts with "proposed"
python scripts/docs/index.py next-card                # the next free number in this checkout
```

## A new card

Cards still share one counter. Take the number `next-card` prints; if another open pull request already holds it, the
second one to merge gets a conflict on the file and renumbers. Renumbering takes the card's own ledger entries along
(`L-T<old>-1` becomes `L-T<new>-1`, file name and heading) and every reference to the card and to them, in one commit:
`doc-refs` checks that an ID exists, not that it names the card you meant. Facts, risks, decisions and questions are numbered within
a card ([docs/fork/ledger/README.md](../ledger/README.md)), so a session without a card adds one before it records any.

```markdown
# T-NN A short title that says what changes

- **Status:** proposed (2026-12-09)
- **Who:** agent
- **Depends on:** none

- **Why:** what was found, and where.
- **Read:** the files and ledger entries to start from.
- **Do:** the steps.
- **Done when:** what must hold.
- **Out of scope:** what this card does not do.
```

**Status** starts with one word: `proposed`, `open`, `in progress`, `done`, `deferred`, `shelved`, `skipped` or `moved`, then
anything that helps in brackets. **Who** is `agent`, `owner` or both (`agent, owner at the machine`). **Depends on** lists
card IDs or `none`. When the card is done, add `- **Result (date):** ...` and set **Status** to `done (date; ...)`.

CI's `doc-refs` job fails when a file here is not named by a `T-` ID or its first heading names another ID, and when a
card lacks **Status**, **Who** or **Depends on** or its **Status** starts with another word.
