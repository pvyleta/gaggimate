// The firmware's check of the boiler temperature before a shot, and its cooling through the steam wand (`bg` in
// evt:status, fork/display/BrewGuard.h). A firmware without it sends no `bg`. No Lingui, so the host tests can import it.

// Where the Calibration page's cooling ends; the same as COLD_C in
// fork/display/BrewGuard.h.
export const COLD_C = 48;

const HOLDS = ['none', 'warm-up', 'too-hot'];
const COOLING = ['off', 'possible', 'running', 'tank-low'];
const RESULTS = ['none', 'cooled', 'stalled', 'timed-out', 'tank-low', 'stopped'];

const seconds = v => (Number.isFinite(v) && v >= 0 ? v : null); // null: no estimate

export function parseBrewGuard(raw) {
  if (!raw || typeof raw !== 'object') return null;
  return {
      hold : HOLDS[raw.h] ?? 'none',
      limit : raw.max,
      secondsToLimit : seconds(raw.s),
      offTarget : !!raw.o,
      cooling : COOLING[raw.c] ?? 'off',
      coolingSecondsLeft : seconds(raw.cs),
      result : RESULTS[raw.cr] ?? 'none',
      // Where the running or the last cooling ends, 0 before the first; null: a
      // firmware that cannot cool to COLD_C.
      coolingGoal : raw.cg ?? null,
  };
}

// Whole degrees for a boiler above the limit, rounded up: 98.3 °C must not read "98 °C, too hot above 98 °C".
export const hotDegrees = temperature => Math.ceil(temperature);

export const minutesLeft = secs => (secs === null ? null : Math.max(1, Math.round(secs / 60)));
