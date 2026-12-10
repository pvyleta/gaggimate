# 16. The fork's code at upstream's bar, not sent upstream

- **Status:** Accepted; amended by [ADR 18](0018-helpful-ids-stay-in-code-comments.md)
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-16 in the ledger

## Context

[ADR 11](0011-goal-a-drop-in-software-swap.md) says that upstreaming is not planned. An earlier session had still warned
that the controller shim has "ugly parts" that a maintainer would object to, and the owner (2026-12-08) wants the fork's
code "on par with the upstream quality expectations, regardless if it will or will not be accepted". Two read-only
reviews of the fork's code found, among other things, about 160 private doc IDs in about 50 files (comment lines were
16 percent of the port's code against upstream's 5 percent), and about 60 `#if GM_*` lines in upstream's files, with code
arranged to keep the stock binary byte-identical (DERIVED; SQ-06, #91, section 2).

## Decision

**The fork's code goes to upstream's bar (SQ-06), without being sent upstream;
[ADR 11](0011-goal-a-drop-in-software-swap.md) stands.** In particular:

- The stock `controller` must stay identical to a pull request's base unless the pull request is labelled
  `stock-binary-changed` with a reason. This replaces "byte-identical always".
- No dead references in code: the fork's docs move to `fork/docs/` and comments cite them by path, never by a bare ID.
- Upstream's naming.
- Three port libraries: `compat`, `runtime` and `boot`.
- Fault injection in its own env.
- Fewer `#if`s in upstream's files, through a hook header, the shim and display plugins.
- A full bootloader cleanup, reflashed at T-54.
- A simulator check after each stage and one bench at the end.

The details are in SQ-06 (#91) section 3.

## Consequences

The comment rule, "never by a bare ID", was amended the same day by [ADR 18](0018-helpful-ids-stay-in-code-comments.md).
The stock-binary rule is AGENTS.md hard rule 3, and CI compares the images.
