# 51. CodeRabbit reviews every pull request, and its threads must be resolved

- **Status:** Accepted; supersedes ADR 48; amended by [ADR 52](0052-the-gate-waits-for-a-running-coderabbit-review.md)
- **Date:** 2026-12-23
- **Decided by:** Owner (2026-12-23)

## Context

[ADR 48](0048-coderabbit-reviews-again-as-an-advisor.md) brought CodeRabbit back as an advisor and turned its automatic
reviews on. Its free plan for open-source repositories works since about 2026-12-18, but below 10 stars it reviews only
on `@coderabbitai review` (BENCH, 2026-12-23: a manual trigger on PR 388 gave a full review in about 9 minutes), and it
ignores that comment from a bot (BENCH, 2026-12-23, PR 401: one from `github-actions[bot]` got no review, the same one
from the owner's account did). The free plan also has a review limit: PR 401's review was refused with "Next included
review available in 36 minutes", about 25 minutes after PR 388's. The owner first asked for CodeRabbit's approval as a
second required review, then chose, given the limit, to have it review every pull request without being required.

## Decision

**CodeRabbit reviews every pull request into `master`, and the gate waits for its threads but not its approval.** The
workflow `fork-coderabbit.yml` posts `@coderabbitai review` on every push to a non-draft pull request into `master` (since 2026-12-23 also into
the `feature/*` branches, which their own ruleset protects with the same rules, minus SonarCloud),
with the owner's fine-grained token `CODERABBIT_TRIGGER_TOKEN`. The ruleset is unchanged: one approval, the Claude
review's ([ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)), and every conversation resolved, which now covers
CodeRabbit's inline findings. CodeRabbit never requests changes (`request_changes_workflow: false`): a "changes
requested" would block the merge until it approves, and its limit can hold that off. Its threads settle nothing for the
Claude review (`.github/claude-review/rules.md`, Later rounds).

## Consequences

- An author answers CodeRabbit's findings like any review comment (AGENTS.md, Git workflow step 4) and resolves the
  thread; the gate waits for that, not for CodeRabbit.
- When the limit is reached, CodeRabbit posts a notice instead of a review and nothing blocks; that push goes without
  its review.
- Pull requests from Dependabot and from other repositories get no secrets, so the workflow skips them; someone writes
  `@coderabbitai review` by hand.
