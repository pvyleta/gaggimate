# 51. CodeRabbit and the Claude review both approve

- **Status:** Accepted; amends ADR 21, supersedes ADR 48
- **Date:** 2026-12-23
- **Decided by:** Owner (2026-12-23)

## Context

[ADR 48](0048-coderabbit-reviews-again-as-an-advisor.md) brought CodeRabbit back as an advisor outside the gate. Its
free plan for open-source repositories works since about 2026-12-18, but below 10 stars it reviews only on
`@coderabbitai review` (BENCH, 2026-12-23: a manual trigger on PR 388 gave a full review in about 9 minutes). The owner
wants both reviewers in the gate.

## Decision

**The merge gate requires two approving reviews: the Claude review's and CodeRabbit's.** The ruleset's approval count
goes from one to two. Nobody else with write access reviews, so the two are those of `github-actions[bot]`
([ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)) and `coderabbitai[bot]`; a CodeRabbit approval counts
(SQ-06 Q2). `.coderabbit.yaml` turns on CodeRabbit's request-changes workflow: it requests changes while one of its
findings is open and approves once they are resolved. The workflow `fork-coderabbit.yml` posts `@coderabbitai review`
on every push to a pull request into `master`, since a push dismisses both approvals. CodeRabbit ignores a comment
from a bot (BENCH, 2026-12-23, PR 401), so the workflow posts it with the owner's fine-grained token
`CODERABBIT_TRIGGER_TOKEN`. CodeRabbit's threads still settle
nothing for the Claude review (`.github/claude-review/rules.md`, Later rounds).

## Consequences

- A pull request waits for both reviews; CodeRabbit can take several rounds, as it did before ADR 21.
- CodeRabbit does not approve a pull request that changes `.coderabbit.yaml`, and the Claude review does not approve
  one that changes its own rules or script ([ADR 37](0037-the-claude-review-approves-changes-to-itself.md) names the
  exceptions); the owner merges those past the gate.
- A pull request from another repository gets no automatic trigger; someone writes `@coderabbitai review` by hand.
- If CodeRabbit's free plan ends again, every pull request blocks: setting the approval count back to one restores
  ADR 21's gate.
