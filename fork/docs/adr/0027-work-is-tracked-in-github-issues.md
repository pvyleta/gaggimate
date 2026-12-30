# 27. Work is tracked in GitHub Issues

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Owner
- **Amended:** 2026-12-30: the project board is closed; an issue's own status says where it stands
  ([git-workflow.md](../development/git-workflow.md#issue-status))

## Context

Task cards (`T-NN`), side quests (`SQ-NN`), the ledger's open questions (`Q-NN`) and shelved ideas lived as Markdown
files in the repository, with a global HANDOVER.md that every session rewrote. Parallel pull requests conflicted on
them, and the state of the work was spread over several files. [ADR 22](0022-one-file-per-ledger-entry-and.md) had made
each card and question a file of its own to stop that. This replaces its cards and questions;
[ADR 29](0029-docs-with-standard-names.md) replaces its facts, risks and decisions.

## Decision

Work is tracked in GitHub Issues on the fork, with labels (`area: ...`, `safety`, `needs: owner`, `needs: machine`,
`on hold`, `shelved`, `priority: P1` to `P3`) and one project board. Every old card, side quest, question and shelved
idea was backfilled as an issue, done ones included, titled with its old ID and linked to its pull requests; a side
quest is a parent issue with its cards as sub-issues. The handover of a piece of work is its issue's closing comment.
Git history is not rewritten: [ISSUES.md](../ISSUES.md) maps the old IDs to the issues.

## Consequences

No card or handover file to keep in sync; a pull request names its issue with `Closes #NN`. The issues are public, like
the repository. Old IDs in commits and code comments resolve through ISSUES.md.
