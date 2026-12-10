# 15. Changes land through pull requests

- **Status:** Accepted; amended by [ADR 20](0020-merge-commits-allowed-for-upstream-merges.md) and [ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-15 in the ledger

## Context

[ADR 13](0013-the-work-lives-on-the-fork.md) landed changes by a local fast-forward of `master`, with no review and no
checks. The owner wanted the fork's code at upstream's bar ([ADR 16](0016-the-fork-code-at-upstream-bar.md)), and
upstream's pull requests pass cla-bot, CodeRabbit, a SonarQube Cloud quality gate, CodeQL and `pio check`. On the fork,
Actions were off, `master` had no protection and auto-merge was not allowed (SQ-06, #91). This replaces ADR 13's local
fast-forward landing.

## Decision

**Changes land through pull requests on the fork.** Agents push branches and open pull requests without asking each
time, docs included. GitHub auto-merge (squash) merges once the required checks pass: `ci-gate`, CodeRabbit, the
SonarQube Cloud gate and CodeQL. Nobody pushes `master`. Flashing, tags and releases stay with the owner. The tools are
CodeRabbit (chill, strict on safety paths), SonarQube Cloud, CodeQL, and the Claude GitHub Action, which acts only on
the owner's `@claude`. The plan is SQ-06 (#91).

## Consequences

Since 2026-12-08 (T-39) a ruleset on `master` requires a pull request, the checks, one approving review (in practice
CodeRabbit's) and resolved conversations, so [ADR 13](0013-the-work-lives-on-the-fork.md)'s local fast-forward landing
is over. Two parts have since changed. Merge commits are allowed for upstream merges
([ADR 20](0020-merge-commits-allowed-for-upstream-merges.md)), and a Claude review replaces CodeRabbit in the gate
([ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)). The gate as it stands is in
[environment.md](../development/environment.md#44-the-merge-gate).
