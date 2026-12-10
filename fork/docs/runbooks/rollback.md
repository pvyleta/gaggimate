# Rollback

## 6. Rollback

1. BlackPill: flash the Gaggiuino STM32 release file kept in phase 1 over DFU, the same way it
   was installed.
2. Module: write the phase 3 full-flash backup back with esptool. That a raw restore brings
   the third-party Gaggiuino loader back is likely but UNVERIFIED; read the loader's README
   before erasing anything.
3. No cable was changed, so nothing else is needed.
