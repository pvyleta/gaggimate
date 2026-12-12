# 37. The Claude review approves changes to itself

- **Status:** Accepted; amended by [ADR 41](0041-the-review-reads-its-rules-from-the-base.md)
- **Date:** 2026-12-11
- **Decided by:** Owner

## Context

[ADR 21](0021-a-claude-review-replaces-coderabbit-in.md) gave no approval to a pull request that changes the review's own
files, so the owner merged those. The owner does not read them, so the manual merge added a wait and no check (#265).

## Decision

The review approves a pull request that changes the review itself under the same rule as any other: no blocking finding.
A change to the script or the rules is still judged by the ones on the base commit, and the STRICT rules for the merge
gate still apply: among them, a review rule weakened without an ADR is blocking.

## Consequences

An agent can change the merge gate without a human. This protection is weaker than it looks: the workflow file runs from
the pull request ([ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)), and it picks where the script and the rules
come from. A pull request that edits `claude-review.yml` can therefore be reviewed by its own weakened script and rules,
and approved by them. Against that stands only a STRICT rule and the model's reading of the diff, and both guard against
mistakes more than against intent.

The pull request that makes this change is still judged by the old script, so the owner merges that one.
