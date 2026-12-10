# 16. The fork's code at upstream's bar, not sent upstream

- **Status:** Accepted; amended by [ADR 18](0018-helpful-ids-stay-in-code-comments.md)
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-16 in the ledger (state: Decided; its comment rule amended by D-18 (2026-12-08))

## Decision

**The fork's code goes to upstream's bar (SQ-06), without being sent upstream (D-11 stands).** The stock `controller` must stay identical to a PR's base unless the PR is labelled `stock-binary-changed` with a reason (replaces "byte-identical always"); no dead references in code: the fork's docs move to `fork/docs/` and comments cite them by path, never by a bare ID; upstream naming; three port libraries (`compat`, `runtime`, `boot`); fault injection in its own env; fewer `#if`s in upstream's files through a hook header, the shim and display plugins; full bootloader cleanup, reflashed at T-54; a simulator check after each stage and one bench at the end. Details: SQ-06 section 3.
