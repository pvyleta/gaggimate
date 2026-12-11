# 39. A new module image is kept only once it runs healthy

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Proposed by the agent doing #148; the owner accepts it by merging that pull request

## Context

[ADR 17](0017-the-module-updates-over-wi-fi.md) has the module update itself over Wi-Fi from the fork's releases, and
keep a new image at once, as upstream does. Arduino's start-up marks every new image valid before `setup()` runs
(`initArduino()` in the core's `esp32-hal-misc.c`). An image that then crash-loops, hangs, or never joins the home Wi-Fi
stays installed, and only USB brings the module back. ESP-IDF can roll an image back by itself: its bootloader starts an
image that an update wrote "pending verify", and if the module restarts before the image is marked valid, it boots the
previous one. Arduino leaves that to the application when the weak `verifyRollbackLater()` returns true. #148 (T-56)
asked for this behind a flag, with three points to settle first.

1. **Restarts inside the window.** Any restart before the image is marked valid rolls it back, a good image included: a
   power-off, a restart from the web UI, or the network watchdog's.
2. **The controller update over J1 at start**, which with the controller's own trial can take minutes.
3. **Whether the module's bootloader was built with rollback on.** If not, the override does nothing.

## Decision

**The module keeps a new image only once it runs healthy** (`GM_MODULE_ROLLBACK` in `display-headless-n16r8`;
`fork/display/ModuleRollback.cpp`, the decision in `ModuleTrial.h` with host tests in `test/fork/test_module_trial`).
`verifyRollbackLater()` returns true, and a task of the module's own looks at it once a second:

- **Healthy** is what the next update needs: on the network the module is set up for (the home Wi-Fi when its
  credentials are saved, since the download comes from there, otherwise its own access point), the web server started,
  and the Arduino loop running. The check runs in its own task so that a stalled loop cannot hold the rollback off.
- **Kept** at the first look on which it is healthy after 60 s of running, so that an image that crashes in its first
  minute goes back.
- **Rolled back** (`esp_ota_mark_app_invalid_rollback_and_reboot()`) if it is not healthy by 180 s. An update that runs
  then finishes first, for up to 120 s more, so that the restart does not cut a controller transfer.

On the three points:

1. **Restarts are not held off; the window is kept short.** A good image is at risk only in its first minute. The network
   watchdog cannot restart the module then (it needs 15 minutes of uptime, `NetworkWatchdogPlugin::rebootAllowed()`).
   A power-off or a restart from the web UI in that minute brings back the image that ran before, which is accepted: that
   image worked, and the update can be repeated.
2. **J1 is left out of the check.** The BlackPill has its own trial and revert for its builds, it is unpowered when the
   module runs off mains on its USB (L-179), and the controller update at start runs alongside the check and holds only
   the rollback, not the keep. A module image that is on the network can always be replaced over Wi-Fi, which is what
   the check protects.
3. **The bootloader has rollback on.** The framework package's `sdkconfig` sets `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`,
   and its prebuilt `bootloader_qio_80m.elf`, which PlatformIO turns into the module's `bootloader.bin` (board
   `LilyGo-T-RGB`, QIO at 80 MHz, no bootloader of the variant's own), has the code: its
   `bootloader_utility_get_selected_boot_partition()` calls `write_otadata()` three times and its
   `bootloader_utility_load_boot_image()` calls `set_actual_ota_seq()`, both compiled only with that option (VERIFIED,
   disassembly, package `3.20017.241212`, 2026-12-11). That the module holds this bootloader is DERIVED: it was flashed
   over USB with PlatformIO's upload, and an update over Wi-Fi never writes the bootloader. The module also shows it at
   its first start after an update: an image the bootloader did not move to "pending verify" is still "new", and the
   module logs that its bootloader does not roll back.

## Consequences

- A module image that crashes, hangs or stays off the network in its first boot after an update goes back to the image
  before by itself, without USB. This covers upstream's own update path too, since the hook is global, so it is a
  candidate for upstream; nothing goes there unless the owner asks.
- An update asked for in the first minute after an update is refused by ESP-IDF (`esp_ota_begin()` returns
  `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` while the image runs on trial) and shows as failed; it works once the image is
  kept.
- A good image can go back: the home Wi-Fi down when it starts, or the machine switched off in its first minute. The
  update is then repeated.
- A rollback is one more restart of the module, with J1 down for the restart (6 to 10 s, L-180), under the BlackPill's
  20 s link-loss stop (hazard H-07).
- Not covered: an image that fails after its first minute, one that is on the network but cannot update (its WebSocket
  or download broken), and both slots bad. USB stays the way back for those.
- The first image with the flag is checked like any other when it comes over Wi-Fi; one written over USB is not on
  trial.
- The rollback has not been seen on the machine yet; the bench steps are in #148.
