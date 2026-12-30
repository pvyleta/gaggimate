import assert from 'node:assert/strict';
import test from 'node:test';
import {
  DEFAULT_HEATER_WATTAGE,
  MIN_HEATER_WATTAGE,
  MAX_HEATER_WATTAGE,
  normalizeHeaterWattage,
  heaterWattageFromSelection,
} from '../src/utils/heaterWattage.js';

test('heater wattage is optional and accepts the supported integer range', () => {
  assert.equal(normalizeHeaterWattage(undefined), undefined);
  assert.equal(normalizeHeaterWattage(MIN_HEATER_WATTAGE), MIN_HEATER_WATTAGE);
  assert.equal(normalizeHeaterWattage(DEFAULT_HEATER_WATTAGE), DEFAULT_HEATER_WATTAGE);
  assert.equal(normalizeHeaterWattage(MAX_HEATER_WATTAGE), MAX_HEATER_WATTAGE);
});

test('heater wattage rejects invalid and out-of-range metadata', () => {
  for (const value of [null, '1360', 1360.5, NaN, Infinity, 299, 1501]) {
    assert.throws(() => normalizeHeaterWattage(value), /Invalid heater wattage/);
  }
});

test('autofill reads wattage from a selected full profile', () => {
  assert.equal(heaterWattageFromSelection({ id: 'custom', heaterWattage: 1100 }), 1100);
  assert.equal(heaterWattageFromSelection({ id: 'custom', settings: {}, heaterWattage: 950 }), 950);
});

test('autofill resolves built-in references and retained imported metadata', () => {
  const profiles = [{ id: 'builtin', heaterWattage: 1360 }];
  assert.equal(heaterWattageFromSelection({ id: 'builtin', hash: 'abc' }, profiles), 1360);
  assert.equal(heaterWattageFromSelection({ id: 'imported', heaterWattage: 950 }, profiles), 950);
});

test('autofill leaves the default unchanged without valid profile wattage', () => {
  const profiles = [{ id: 'builtin' }];
  for (const selection of [null, {}, { id: 'builtin' }, { heaterWattage: 1501 }]) {
    assert.equal(heaterWattageFromSelection(selection, profiles), undefined);
  }
});
