// Why the display would refuse an update started now, from the status ApiService keeps, or null. Same order as
// otaStartRefusal() in src/display/core/OtaStartGate.h; whether an update is offered comes from res:ota-settings.
export function updateBlockedBy(status) {
  const state = status?.system?.state;
  if (state === 'updating') return 'updating';
  if (status?.process?.a) return 'process';
  if (state === 'autotuning') return 'autotune';
  return null;
}

// Why the Update buttons are disabled, or null when one can be pressed or there is nothing to say. `ota` is
// res:ota-settings. With nothing offered the end of a shot would not enable them, so that is reported before a running
// process. Until an update check has succeeded there is no latestVersion, and nothing to report.
export function updateGreyReason(status, ota) {
  const blocked = updateBlockedBy(status);
  if (blocked === 'updating' || ota.controllerUpdateAvailable || ota.displayUpdateAvailable) {
    return blocked;
  }
  return ota.latestVersion ? 'current' : null;
}

const REFUSAL_REASONS = new Set(['updating', 'process', 'autotune', 'nothing']);

// The reason of an evt:ota-refused if it answers this page's req:ota-start `rid`, else null. The display sends the event
// to every client.
export function updateRefusal(message, rid) {
  if (!rid || message?.rid !== rid) return null;
  return REFUSAL_REASONS.has(message.reason) ? message.reason : 'other';
}
