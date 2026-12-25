# 21. A Claude review replaces CodeRabbit in the merge gate

- **Status:** Accepted; amended by [ADR 37](0037-the-claude-review-approves-changes-to-itself.md), [ADR 38](0038-the-pc-runs-only-what-covers-the-change.md), [ADR 51](0051-coderabbit-reviews-every-pull-request.md) and [ADR 52](0052-the-gate-waits-for-a-running-coderabbit-review.md)
- **Date:** 2026-12-09
- **Decided by:** Owner
- **Was:** D-21 in the ledger

## Context

[ADR 15](0015-changes-land-through-pull-requests.md) made CodeRabbit the approving reviewer of the merge gate. It had
weaknesses as the gate: its check is green whether or not it objects, it does not approve a change to its own settings
(the pull request that introduced them needed the owner's admin bypass), and reviews took many rounds (that pull request
took 8, of about 10 minutes each). On 2026-12-09 its free trial ran out ("You've exhausted your trial carrots for reviews"),
which left every open pull request blocked, and the owner will not pay for it. Qodo's PR-Agent on the Max plan's monthly
API credits was the other option: it reviews the diff more shallowly and would stop when the credits run out. This
replaces CodeRabbit in ADR 15's gate.

## Decision

**A Claude review replaces CodeRabbit in the merge gate.** The workflow `claude-review.yml` runs Claude Code
(anthropics/claude-code-action) on the owner's Max subscription token with read-only tools.
`fork/scripts/ci/claude_review.py` posts its findings as one review from `github-actions[bot]` and approves when no
finding is blocking. The ruleset requires the check `claude-review` in place of `CodeRabbit`, the approval rule is
unchanged, and the repository lets Actions approve pull requests. CodeRabbit's path rules, and what it learned from the
owner's replies, move to `.github/claude-review/rules.md`. `fork/scripts/dev/local_review.sh` runs the same rules
through the local `claude` CLI.

The script and the rules run from the base commit, a pull request that changes them gets no approval, and only the
owner's thread replies reach Claude. The workflow file itself still comes from the pull request (a `pull_request`
workflow), so a pull request that edits it could change its own review. The owner accepts that gap because only the
owner's account opens pull requests.

## Consequences

T-54's CodeRabbit comparison and SQ-06's "every CodeRabbit comment" now mean the Claude review. Every review runs on the
owner's Claude usage. The set-up is in [environment.md](../development/environment.md#43-reviewers-and-services) and
[the merge gate](../development/environment.md#44-the-merge-gate).
