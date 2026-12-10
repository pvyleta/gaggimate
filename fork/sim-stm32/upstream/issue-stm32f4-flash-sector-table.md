**Title:** STM32F4_FlashController: sectors 4 and 5 have the wrong size

**Renode:** 1.17.1 (renode-infrastructure `137582ff`), `src/Emulator/Peripherals/Peripherals/MTD/STM32F4_FlashController.cs`

The `Sectors` table gives sector 4 a size of 16 KB (`0x4000` at `0x10000`) and sector 5 a size of 64 KB (`0x10000` at
`0x20000`). On the STM32F4 parts this model covers, sector 4 is 64 KB (`0x10000`-`0x1FFFF`) and sector 5 is 128 KB
(`0x20000`-`0x3FFFF`); sectors 0 to 3 are 16 KB and sectors 6 to 11 are 128 KB, as the table already has them (RM0383
table 4 for the F411; RM0090 and RM0368 for the F40x/F41x/F42x/F43x and the F401).

So a sector erase of sector 4 leaves `0x14000`-`0x1FFFF` as it was, and one of sector 5 leaves `0x30000`-`0x3FFFF` as it
was. Firmware that erases and then checks the sector (a bootloader, EEPROM emulation) fails in Renode where it works on the
chip; firmware that does not check carries stale data on.

Found with an STM32F411 bootloader that erases sectors 1 to 5 for an application slot and checks that every word reads
`0xFFFFFFFF`; the same bootloader works on the chip.

**Fix:** the attached patch (two lines in the table).

**Other differences from the chip**, not in the patch, in case a fuller model is of interest:

- An erase is instant: `BSY` is never set, and `EOP` and the error flags are tags.
- CPU writes to flash land whether or not `PG` is set or the interface is locked, whatever the access size and `PSIZE`, and
  they overwrite the old value, where the chip can only clear bits (a word written over unerased flash reads back as
  old AND new). No error flag (`PGSERR`, `PGPERR`, `PGAERR`, `WRPERR`) is ever set.

We model these for our own STM32F411 tests in a load-time model: `BSY` held for the datasheet's typical erase and program
times through `machine.ScheduleAction`, and CPU writes routed to the controller through
`IBusController.SetHookBeforePeripheralWrite` on the flash memory, with the flash pages marked for IO access
(`SetPageAccessViaIo`) only while the interface is unlocked, since marking them for good makes every data read from flash
slow (four times slower boot in our case). Happy to share it if that approach suits Renode.
