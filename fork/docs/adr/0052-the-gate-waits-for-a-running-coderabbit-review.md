# 52. The gate waits for a CodeRabbit review only while it runs

- **Status:** Accepted; amends ADR 51
- **Date:** 2026-12-23
- **Decided by:** Owner (2026-12-23)

## Context

[ADR 51](0051-coderabbit-reviews-every-pull-request.md) made the gate wait for CodeRabbit's threads, not its approval.
A thread only holds a merge if it exists when the required checks pass, and the Claude review usually lands before
CodeRabbit's (about 3 against about 9 minutes, PRs 388 and 401, 2026-12-23), so a pull request could merge before
CodeRabbit's findings arrived. Waiting for CodeRabbit every time would stall merges when its free review limit is used
up. The owner asked to wait only when a review has started.

## Decision

**A required check `coderabbit` holds the merge while CodeRabbit reviews the pushed commit, and only then.** The job in
`fork-coderabbit.yml` runs `fork/scripts/ci/coderabbit_wait.py`, from the base branch, after the trigger. It reads
CodeRabbit's summary comment and reviews on the pull request:

- a review of the head commit, or a summary naming it as covered: the review is in, pass;
- the summary shows a review in progress: wait, at most 40 minutes, then pass with a warning;
- the summary shows the review limit for that commit, or no review of it starts within 150 s: CodeRabbit is not
  reviewing, pass.

Each state of the summary names the commit it is about, so the script matches the head commit rather than comparing
times: CodeRabbit can start before the check does. A failed API call is logged and polled again.

The ruleset requires `coderabbit` beside `ci-gate`, `claude-review`, CodeQL and SonarQube Cloud.

## Consequences

- A pull request whose CodeRabbit review starts within the 150 s grace merges only after its findings are in, and they
  must be resolved; a review that starts later, or runs past 40 minutes, does not hold the merge.
- One that CodeRabbit does not review waits about 2.5 minutes more than before, inside the Claude review's run time.
- The script reads CodeRabbit's comment format, which CodeRabbit can change. If it does, the check passes after the
  grace period or the 40-minute limit; it does not block for good.
- Dependabot's and other repositories' pull requests are not asked for, and the check passes without waiting.
- An edited title or description runs the check again, without asking CodeRabbit. GitHub takes a required check from the
  workflow's latest run on the commit: a run that left `coderabbit` out blocked PRs 466, 471 and 475 (BENCH, 2026-12-24).
