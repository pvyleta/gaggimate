import assert from 'node:assert/strict';
import test from 'node:test';
import { updateBlockedBy } from '../src/utils/updateBlock.js';

const ready = { state: 'ready' };

test('an idle machine blocks no update', () => {
  assert.equal(updateBlockedBy({ process: null, system: ready }), null);
  // A finished process stays in the status with a = 0 until it is cleared.
  assert.equal(updateBlockedBy({ process: { a: 0, s: 'brew' }, system: ready }), null);
});

test('a status not received yet blocks no update', () => {
  assert.equal(updateBlockedBy(undefined), null);
  assert.equal(updateBlockedBy({ process: null, system: null }), null);
});

test('a running process blocks the update', () => {
  assert.equal(updateBlockedBy({ process: { a: 1, s: 'brew' }, system: ready }), 'process');
});

test('the autotune and another update block it, in the module order', () => {
  assert.equal(updateBlockedBy({ process: null, system: { state: 'autotuning' } }), 'autotune');
  assert.equal(updateBlockedBy({ process: null, system: { state: 'updating' } }), 'updating');
  assert.equal(updateBlockedBy({ process: { a: 1 }, system: { state: 'updating' } }), 'updating');
});
