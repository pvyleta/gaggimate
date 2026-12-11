import assert from 'node:assert/strict';
import test from 'node:test';
import { updateBlockedBy, updateGreyReason } from '../src/utils/updateBlock.js';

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

const offer = { latestVersion: '1.2.0', displayUpdateAvailable: true };
const none = { latestVersion: '1.2.0' };
const idle = { process: null, system: ready };
const brewing = { process: { a: 1 }, system: ready };

test('an offered update on an idle machine needs no banner', () => {
  assert.equal(updateGreyReason(idle, offer), null);
  assert.equal(
    updateGreyReason(idle, { latestVersion: '1.2.0', controllerUpdateAvailable: true }),
    null,
  );
});

test('the banner says what blocks an offered update', () => {
  assert.equal(updateGreyReason(brewing, offer), 'process');
});

test('with nothing offered the banner says so, during a shot too', () => {
  assert.equal(updateGreyReason(idle, none), 'current');
  assert.equal(updateGreyReason(brewing, none), 'current');
});

test('before a successful update check the banner does not claim the module is current', () => {
  assert.equal(updateGreyReason(idle, { latestVersion: '' }), 'unchecked');
});

test('an update under way comes before the offer', () => {
  assert.equal(
    updateGreyReason({ process: null, system: { state: 'updating' } }, none),
    'updating',
  );
});
