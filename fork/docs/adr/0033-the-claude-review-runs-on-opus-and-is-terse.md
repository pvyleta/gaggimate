# 33. The Claude review runs on Opus and is terse

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Owner

## Context

The review of [ADR 21](0021-a-claude-review-replaces-coderabbit-in.md) ran on Sonnet unless a STRICT path changed, and
wrote long summaries and findings. The owner asked for Opus and for CodeRabbit's shorter style.

## Decision

Every review, on GitHub and on the PC, runs on Opus. The summary is one or two sentences, a finding is a short title and
up to three sentences with the suggested fix folded, and nits are folded into the review's text without a thread.

## Consequences

Each run uses more of the owner's Claude subscription. A nit no longer has to be resolved before a merge. What blocks a
merge does not change.
