# 37. The Claude review approves changes to itself

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Owner

## Context

[ADR 21](0021-a-claude-review-replaces-coderabbit-in.md) gave no approval to a pull request that changes the review's own
files, so the owner merged those. The owner does not read them, so the manual merge added a wait and no check (#265).

## Decision

The review approves a pull request that changes the review itself under the same rule as any other: no blocking finding.
The script and the rules still run from the base commit, and the STRICT rules for the merge gate still apply: among
them, a review rule weakened without an ADR is blocking.

## Consequences

An agent can change the merge gate without a human. A weakening is judged by the rules in force before it, but only by
the model's reading of them, and an agent can write the ADR that those rules ask for. The workflow file still runs from the pull
request, as ADR 21 records.

The pull request that makes this change is still judged by the old script, so the owner merges that one.
