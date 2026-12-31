import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';

import {
    COLD_C,
    hotDegrees,
    minutesLeft,
    parseBrewGuard
} from '../src/utils/brewGuard.js';

test('a firmware without the check gives no guard', () => {
  assert.equal(parseBrewGuard(undefined), null);
  assert.equal(parseBrewGuard(null), null);
});

test('the compact form reads as names, and an unknown time as null', () => {
    assert.deepEqual(
        parseBrewGuard(
            {h : 2, max : 98, s : -1, o : true, c : 1, cs : -1, cr : 2}),
        {
            hold : 'too-hot',
            limit : 98,
            secondsToLimit : null,
            offTarget : true,
            cooling : 'possible',
            coolingSecondsLeft : null,
            result : 'stalled',
            coolingGoal : null,
        });
    assert.equal(parseBrewGuard({cg : 0}).coolingGoal, 0);
    assert.equal(parseBrewGuard({h : 9, c : 9, cr : 9}).hold, 'none');
});

test(
    'the module cools to the same temperature, below the 50 °C a PID autotune needs',
    () => {
        const header = readFileSync(
            new URL('../../fork/display/BrewGuard.h', import.meta.url), 'utf8');
        assert.equal(Number(/COLD_C = ([\d.]+)f/.exec(header)[1]), COLD_C);
        assert.ok(COLD_C < 50);
    });

test('a boiler just above the limit does not read as the limit', () => {
  assert.equal(hotDegrees(98.1), 99);
  assert.equal(minutesLeft(null), null);
  assert.equal(minutesLeft(10), 1);
  assert.equal(minutesLeft(840), 14);
});
