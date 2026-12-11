// Why the module would refuse an update started now, from the status the web app already has (ApiService's merged
// evt:status), or null. The module's own rules are in src/display/core/OtaStartGate.h, in the same order; it still
// checks on req:ota-start and answers evt:ota-refused, so this only greys the Update buttons. Whether an update is
// offered at all the buttons read from res:ota-settings.
export function updateBlockedBy(status) {
  const state = status?.system?.state;
  if (state === 'updating') return 'updating';
  if (status?.process?.a) return 'process';
  if (state === 'autotuning') return 'autotune';
  return null;
}

// Why the Update buttons are grey, for the banner above them, or null. `ota` is res:ota-settings. With nothing offered
// the end of a shot would not bring the buttons back, so that comes before what blocks; an update under way comes before
// both. latestVersion stays empty until an update check has succeeded.
export function updateGreyReason(status, ota) {
  const blocked = updateBlockedBy(status);
  if (blocked === 'updating' || ota.controllerUpdateAvailable || ota.displayUpdateAvailable) {
    return blocked;
  }
  return ota.latestVersion ? 'current' : 'unchecked';
}
