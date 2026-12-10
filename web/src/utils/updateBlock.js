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
