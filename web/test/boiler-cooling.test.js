import test from 'node:test';
import assert from 'node:assert/strict';
import {
  COOLED_READINGS,
  COOLING_MAX_S,
  COOLING_PRESSURE_BAR,
  DEFAULT_COOLING_TARGET_C,
  coolingProfile,
  countCooledReadings,
  parseCoolingTarget,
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

test('the target accepts numbers in range, with a comma or a point', () => {
  assert.equal(parseCoolingTarget(String(DEFAULT_COOLING_TARGET_C)), DEFAULT_COOLING_TARGET_C);
  assert.equal(parseCoolingTarget(' 42,5 '), 42.5);
  assert.equal(parseCoolingTarget('20'), 20);
  assert.equal(parseCoolingTarget('90'), 90);
  for (const bad of ['', ' ', 'abc', '19', '91', null, undefined]) {
    assert.ok(Number.isNaN(parseCoolingTarget(bad)), `${bad} is refused`);
  }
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
