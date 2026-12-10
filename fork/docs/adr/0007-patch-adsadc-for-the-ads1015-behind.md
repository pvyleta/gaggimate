# 7. Patch ADSAdc for the ADS1015 behind a build flag

- **Status:** Accepted
- **Date:** 2026-12-05
- **Decided by:** Owner (chose), Assistant (did)
- **Was:** D-07 in the ledger (state: Implemented, builds)

## Decision

ADC: patch `ADSAdc` for the ADS1015 (behind `-DGM_ADC_ADS1015`) instead of replacing U4. The default ADS1115 path stays untouched.
