# 7. Patch ADSAdc for the ADS1015 behind a build flag

- **Status:** Accepted
- **Date:** 2026-12-05
- **Decided by:** Owner (chose), Assistant (did)
- **Was:** D-07 in the ledger

## Context

The V3 board's pressure ADC, U4, is drawn as a 12-bit ADS1015, and Gaggiuino's own firmware uses one at address 0x48.
GaggiMate's `ADSAdc` drives the 16-bit ADS1115: its data rate code, its conversion time and its step
(`6.144 / 32767`) are those of that chip. Two ways were open: swap U4 for an ADS1115, which is a change to the board, or
make the driver handle the chip that is there. The owner chose the second.

## Decision

Patch `ADSAdc` for the ADS1015 behind `-DGM_ADC_ADS1015`, instead of replacing U4. The default ADS1115 path stays
untouched.

## Consequences

The stock envs build as before, since the flag is set only in the fork's controller env. With the flag the driver uses
data rate code 3 (920 SPS) and a step of `6.144 / 2047`
([gaggimate.md](../architecture/gaggimate.md#62-the-pressure-adc)). A board that carries an ADS1115 builds without the
flag. Which chip is fitted was settled later by a conversion time of 7,849 to 7,856 us on the owner's board, which is an
ADS1015 (BENCH, L-155); the marking on U4 was not read
([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md#72-the-pressure-adc)).
