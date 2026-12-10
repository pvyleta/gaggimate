# 15. Changes land through pull requests

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-15 in the ledger (state: Decided)

## Decision

**Changes land through PRs on the fork.** Agents push branches and open PRs without asking each time, docs included; GitHub auto-merge (squash) merges once the required checks pass (`ci-gate`, CodeRabbit, the SonarQube Cloud gate, CodeQL). Nobody pushes `master`. Flashing, tags and releases stay with the owner. **In force since 2026-12-08 (T-39):** a ruleset on `master` requires a PR, the checks, one approving review (in practice CodeRabbit's) and resolved conversations; D-13's local ff-only landing is over. Tools: CodeRabbit (chill, strict on safety paths), SonarQube Cloud, CodeQL, the Claude GitHub Action on the owner's `@claude` only. Plan: SQ-06 (#91).
