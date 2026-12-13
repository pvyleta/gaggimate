# 46. The Kimi review is removed

- **Status:** Accepted; supersedes ADR 45
- **Date:** 2026-12-13
- **Decided by:** Owner, in [#360](https://github.com/pvyleta/gaggimate/issues/360) (2026-12-13)

## Context

[ADR 45](0045-kimi-is-an-independent-second-review-gate.md) added Kimi as a second review gate beside Claude. Its
workflow merged in #361, but the ruleset never required `kimi-review`. The owner's Kimi subscription then ended, so the
review has no credential to run with.

## Decision

**The Kimi review is removed.** Its workflow, script, tests, agent, rules, npm lockfile, Dependabot entry and the
`KIMI_API_KEY` secret go. [ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)'s single Claude review stays the
one AI gate.

## Consequences

The merge gate is as it was before ADR 45. Adding a second reviewer again starts from a new ADR; the removed files are
in the history of #361.
