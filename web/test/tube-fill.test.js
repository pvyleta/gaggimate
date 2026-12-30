import assert from 'node:assert/strict';
import test from 'node:test';
import { START_BLOCK } from '../src/utils/machineProcess.js';
import {
  TUBE_FILL_BLOCK,
  TUBE_FILL_MAX_C,
  TUBE_FILL_ML,
  TUBE_FILL_S,
  ranToEnd,
  tubeFillBlock,
  tubeFillProfile,
} from '../src/utils/tubeFill.js';

test('the profile sends 2 and 1 ml/s in turn through the group, heater off, for 90 s', () => {
  const p = tubeFillProfile();
  assert.equal(p.utility, true, 'not saved to the shot history');
  assert.ok(p.temperature < 5, 'the heater stays off in a cold room too');
  assert.ok(p.phases.every(phase => phase.valve === 1 && phase.pump.target === 'flow'));
  assert.deepEqual(
    p.phases.map(phase => [phase.duration, phase.pump.flow]),
    [
      [15, 2],
      [15, 1],
      [15, 2],
      [15, 1],
      [15, 2],
      [15, 1],
    ],
  );
  assert.equal(TUBE_FILL_S, 90);
  assert.equal(TUBE_FILL_ML, 135);
});

test('nothing starts on a hot boiler or without a connection; the boost warm-up does not matter', () => {
  const state = (status, connected = true) => ({
    connected,
    status: { process: null, currentTemperature: 20, ...status },
  });
  assert.equal(tubeFillBlock(state({})), null);
  assert.equal(tubeFillBlock(state({ currentTemperature: TUBE_FILL_MAX_C })), null);
  assert.equal(tubeFillBlock(state({ currentTemperature: 98.1 })), TUBE_FILL_BLOCK.TOO_HOT);
  assert.equal(tubeFillBlock(state({ brewHeld: true })), null);
  assert.equal(tubeFillBlock(state({ process: { a: 1 } })), START_BLOCK.BUSY);
  assert.equal(tubeFillBlock(state({}, false)), START_BLOCK.DISCONNECTED);
  // The steam process that Steam mode keeps running is the run's to end.
  assert.equal(tubeFillBlock(state({ mode: 2, process: { a: 1 } })), null);
  assert.equal(tubeFillBlock(state({ mode: 2, process: { a: 1, l: 'Flush' } })), START_BLOCK.BUSY);
  assert.equal(
    tubeFillBlock(state({ mode: 2, process: { a: 1 }, currentTemperature: 120 })),
    TUBE_FILL_BLOCK.TOO_HOT,
  );
});

test('a run stopped at the machine did not run to its end', () => {
  assert.equal(ranToEnd(90_400), true);
  assert.equal(ranToEnd(40_000), false);
});
