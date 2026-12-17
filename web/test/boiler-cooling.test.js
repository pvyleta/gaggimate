import test from 'node:test';
import assert from 'node:assert/strict';
import {
  COOLED_READINGS,
  COOLING_MAX_S,
  COOLING_PRESSURE_BAR,
  COOLING_TARGET_C,
  coolingProfile,
  coolingSupported,
  countCooledReadings,
} from '../src/utils/boilerCooling.js';

test('the cooling profile holds a low pressure, heater off, and is not saved to the history', () => {
  const p = coolingProfile();
  assert.equal(p.utility, true);
  assert.ok(p.temperature <= 25, 'the brew temperature is far below any boiler that needs cooling');
  assert.equal(p.phases.length, 1);
  const [phase] = p.phases;
  assert.equal(phase.phase, 'brew');
  assert.equal(phase.pump.target, 'pressure');
  assert.equal(phase.pump.pressure, COOLING_PRESSURE_BAR);
  assert.equal(phase.duration, COOLING_MAX_S);
  assert.ok(!phase.targets, 'only the web UI or the time limit ends the run');
});

test('the run stops below the 50 C a PID autotune needs', () => {
  assert.ok(COOLING_TARGET_C < 50);
});

test('the run ends only on readings in a row at or below the target', () => {
  const feed = readings => readings.reduce((n, r) => countCooledReadings(n, r, 45), 0);
  assert.equal(feed([60, 50, 45]), 1);
  assert.equal(feed([60, 44, 46, 44]), 1, 'a high reading resets the count');
  assert.equal(feed([44, Number.NaN, 44]), 2, 'a missing reading leaves the count');
  assert.equal(feed([60, 0, -1]), 0, 'a failed reading of 0 C or below does not count as cooled');
  assert.equal(feed([44, 0, 44]), 2, 'and leaves the count as it is');
  assert.ok(feed([50, 45, 44.5]) >= COOLED_READINGS);
});

test('the card is offered only with a pressure sensor and a single boiler', () => {
  assert.equal(coolingSupported({ pressure: true, dualBoiler: false }), true);
  assert.equal(coolingSupported({ pressure: false, dualBoiler: false }), false);
  assert.equal(coolingSupported({ pressure: true, dualBoiler: true }), false);
  assert.equal(coolingSupported(undefined), false);
});
