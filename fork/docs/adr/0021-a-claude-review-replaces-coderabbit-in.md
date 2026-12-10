# 21. A Claude review replaces CodeRabbit in the merge gate

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Owner
- **Was:** D-21 in the ledger (state: Decided)

## Decision

**A Claude review replaces CodeRabbit in the merge gate.** CodeRabbit's free trial ran out ("You've exhausted your trial carrots for reviews") and left every open pull request blocked; the owner will not pay for it. The workflow `claude-review.yml` runs Claude Code (anthropics/claude-code-action) on the owner's Max subscription token with read-only tools; `fork/scripts/ci/claude_review.py` posts its findings as one review from `github-actions[bot]` and approves when no finding is blocking. The ruleset requires the check `claude-review` in place of `CodeRabbit`, the approval rule is unchanged, and the repository lets Actions approve pull requests. CodeRabbit's path rules and what it learned from the owner's replies moved to `.github/claude-review/rules.md`; `fork/scripts/dev/local_review.sh` runs the same rules through the local `claude` CLI. The script and rules run from the base commit, a pull request that changes them gets no approval, and only the owner's thread replies reach Claude; the workflow file itself still comes from the pull request (a `pull_request` workflow), so a pull request that edits it could change its own review, a gap the owner accepts because only the owner's account opens pull requests. T-54's CodeRabbit comparison and SQ-06's "every CodeRabbit comment" now mean the Claude review. Chosen over Qodo's PR-Agent on the Max plan's monthly API credits, which reviews the diff more shallowly and would stop when the credits run out. ENVIRONMENT.md sections 4.3 and 4.4.
