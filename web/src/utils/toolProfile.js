// The profiles the pump tools (the pump calibrations, Tube fill) select for a run and delete after it. The page
// puts the machine back, so a page that dies during a run leaves the tool's profile selected, with a brew temperature of
// 20 or 30 °C, until the module puts it back after a minute (fork/display/ToolRunCleanup.h). This tells that state and
// which profile to put back. No I/O but localStorage and no Lingui, so the host tests can import it; small, because every
// page loads it.
import { signal } from '@preact/signals';

export const CALIBRATION_PROFILE_ID = 'pump-flow-calibration';
export const SETUP_PROFILE_ID = 'pump-flow-calibration-setup';
export const RUN_PROFILE_ID = 'pump-flow-calibration-run';
export const TUBE_FILL_PROFILE_ID = 'tube-fill';
// Up to v1.10.0 the page ran the cooling below 50 °C on this one: an update may find it still selected.
const OLD_COOLING_PROFILE_ID = 'boiler-cooling';

// The module has the same list: PROFILE_IDS in fork/display/ToolRunCleanup.h.
export const TOOL_PROFILE_IDS = new Set([
  CALIBRATION_PROFILE_ID,
  SETUP_PROFILE_ID,
  RUN_PROFILE_ID,
  TUBE_FILL_PROFILE_ID,
  OLD_COOLING_PROFILE_ID,
]);
export const isToolProfile = id => TOOL_PROFILE_IDS.has(id);

// How many runs of this page are under way, their clean-up included.
export const toolRuns = signal(0);

// The id of a tool's profile that is selected with nothing using it, or null. With the connection down the machine's
// state is unknown.
export function leftOverProfile({ connected, status }, runs) {
  if (!connected || runs > 0 || status.process?.a === 1) return null;
  return isToolProfile(status.selectedProfileId) ? status.selectedProfileId : null;
}

// The profile of the machine's list to select in place of a tool's: the one that was selected before the run, if it
// still exists; else the first favorite, else the first in the list. Those two leave out utility profiles such as
// Backflush: nobody brews with them, and the module always has some.
export function profileToPutBack(profiles, previousId) {
  const others = profiles.filter(p => !isToolProfile(p.id));
  const brewing = others.filter(p => !p.utility);
  return (
    others.find(p => p.id === previousId) ?? brewing.find(p => p.favorite) ?? brewing[0] ?? null
  );
}

// The profile that was selected before a run, for the page that comes after one that died. Without localStorage
// (blocked by the browser) profileToPutBack() makes the choice alone.
const PREVIOUS_PROFILE_KEY = 'gaggimate.toolPreviousProfile';

export function previousProfile() {
  try {
    return globalThis.localStorage.getItem(PREVIOUS_PROFILE_KEY);
  } catch {
    return null;
  }
}

export function rememberPreviousProfile(id) {
  try {
    if (id) globalThis.localStorage.setItem(PREVIOUS_PROFILE_KEY, id);
    else globalThis.localStorage.removeItem(PREVIOUS_PROFILE_KEY);
  } catch {
    // See above.
  }
}
