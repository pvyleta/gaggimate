# 48. CodeRabbit reviews again, as an advisor outside the gate

- **Status:** Superseded by [ADR 51](0051-coderabbit-reviews-every-pull-request.md)
- **Date:** 2026-12-15
- **Decided by:** Owner (2026-12-15)

## Context

[ADR 21](0021-a-claude-review-replaces-coderabbit-in.md) switched CodeRabbit off when its free trial ran out and put
the Claude review in the merge gate. On 2026-12-15 CodeRabbit offered the owner its free plan for open-source
repositories, and the app was still installed on the fork. The owner asked to turn its reviews back on.

## Decision

**CodeRabbit reviews every non-draft pull request again, as an advisor.** `.coderabbit.yaml` turns automatic reviews
on, with the chill profile, AGENTS.md and the Claude review's rules as its guidelines. It is not part of the merge
gate: it posts no status check and never requests changes, the ruleset is unchanged, and its threads settle nothing
for the Claude review (`.github/claude-review/rules.md`, Later rounds): a resolved CodeRabbit thread does not stop the
Claude review from raising a blocking point. Its comments are answered like
any review comment (AGENTS.md, Git workflow step 4).

## Consequences

The Claude review stays the one gate. If CodeRabbit's free plan ends, setting `auto_review.enabled: false` switches it
off without blocking anything. T-91 (removing `.coderabbit.yaml`) no longer applies.
