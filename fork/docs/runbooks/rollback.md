# Rollback to Gaggiuino

How to go back from GaggiMate to Gaggiuino on this machine, for the owner. No backups of either board exist: the owner
skipped them (T-11), and that is accepted as R-21 in the [hazard log](../safety/hazard-log.md#former-risk-entries). A
rollback therefore installs current Gaggiuino releases rather than restoring the old images. Going back from one fork
build to another is in [releasing.md](releasing.md) section 7.4.

## 1. Steps

Flash both boards with the machine unplugged at the wall. They change together, never one alone: Gaggiuino's link
between the boards is not taken to be compatible with GaggiMate's ([module.md](../hardware/module.md) section 2).

1. **BlackPill:** flash a current Gaggiuino STM32 release the way Gaggiuino's instructions say
   ([sources.md](../hardware/sources.md)), over DFU, as it was first installed: the STM32's own bootloader on the
   BlackPill's USB-C, entered by holding BOOT0 and tapping NRST. It is written from the start of the flash, so it also
   replaces the fork's bootloader (DERIVED).
2. **Module:** install the third-party Gaggiuino loader and its image again, as they were first installed (L-135;
   [module.md](../hardware/module.md) section 1), then enter the Wi-Fi settings again.
3. No cable was changed ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)), so nothing else is needed.

The original plan's rollback (PLAN section 6, which this runbook replaces) counted on the backups of its phase 3
([plan-2026-12.md](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/plan-2026-12.md)): the Gaggiuino STM32 file kept from the first install and a
full-flash backup of the module. Neither exists.

## 2. Coming back to GaggiMate

The BlackPill needs the fork's bootloader and slot A over the ST-Link again ([releasing.md](releasing.md) section 7.6,
[firmware-update.md](../architecture/firmware-update.md) section 11.5), and the module a USB flash of
`display-headless-n16r8` ([releasing.md](releasing.md) section 7.5). After that, updates go over Wi-Fi as before.
