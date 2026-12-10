# 12. Weight targets without a scale: upstream's virtual scale

- **Status:** Accepted
- **Date:** 2026-12-06
- **Decided by:** Owner (asked), Assistant (did, T-08)
- **Was:** D-12 in the ledger (state: Implemented, builds. Accuracy untested.)

## Decision

Weight targets without a scale: enable upstream's virtual scale (the pump flow estimate) in `env:display-headless-n16r8` with `-DNIGHTLY_BUILD`, since that flag gates nothing else here. Re-check `grep -rn NIGHTLY_BUILD src lib` after every rebase on upstream.
