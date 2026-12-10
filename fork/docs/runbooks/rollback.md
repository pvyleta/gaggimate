# Rollback

How to go back from GaggiMate to Gaggiuino on this machine. No backups of the boards were taken: the owner skipped them
(T-11, accepted as R-21 in the [hazard log](../safety/hazard-log.md#r-21) on 2026-12-06), so a rollback installs current
Gaggiuino releases rather than restoring the old images.

1. BlackPill: flash a current Gaggiuino STM32 release, the way Gaggiuino's instructions say. It starts at the beginning
   of flash, so it also replaces the fork's bootloader.
2. Module: reinstall the third-party Gaggiuino loader and its image on the headless module, as it was first installed
   (L-135), then enter the Wi-Fi settings again.
3. No cable was changed, so nothing else is needed.

The original plan (PLAN section 6, archived in [plan-2026-12.md](../lab-notebook/plan-2026-12.md)) assumed a kept
Gaggiuino STM32 file and a full-flash backup of the module; neither exists.
