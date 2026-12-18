import assert from 'node:assert/strict';
import test from 'node:test';
import { updateBlockedBy, updateGreyReason, updateRefusal } from '../src/utils/updateBlock.js';

const ready = { state: 'ready' };
const idle = { process: null, system: ready };
const brewing = { process: { a: 1, s: 'brew' }, system: ready };
const updating = { process: null, system: { state: 'updating' } };

test('an idle machine blocks no update', () => {
  assert.equal(updateBlockedBy(idle), null);
  // A finished process stays in the status with a = 0 until it is cleared.
  assert.equal(updateBlockedBy({ process: { a: 0, s: 'brew' }, system: ready }), null);
});

test('a status not received yet blocks no update', () => {
  assert.equal(updateBlockedBy(undefined), null);
  assert.equal(updateBlockedBy({ process: null, system: null }), null);
});

test('a process, the autotune and another update block it, in the order the display checks them', () => {
  assert.equal(updateBlockedBy(brewing), 'process');
  assert.equal(updateBlockedBy({ process: null, system: { state: 'autotuning' } }), 'autotune');
  assert.equal(updateBlockedBy(updating), 'updating');
  assert.equal(updateBlockedBy({ process: { a: 1 }, system: { state: 'updating' } }), 'updating');
});

const offer = { latestVersion: '1.2.0', displayUpdateAvailable: true };
const none = { latestVersion: '1.2.0' };

test('an offered update on an idle machine can be started', () => {
  assert.equal(updateGreyReason(idle, offer), null);
  assert.equal(
    updateGreyReason(idle, { latestVersion: '1.2.0', controllerUpdateAvailable: true }),
    null,
  );
});

test('an offered update says what blocks it', () => {
  assert.equal(updateGreyReason(brewing, offer), 'process');
});

test('with nothing offered the reason is that, during a shot too', () => {
  assert.equal(updateGreyReason(idle, none), 'current');
  assert.equal(updateGreyReason(brewing, none), 'current');
  assert.equal(updateGreyReason(idle, { latestVersion: '' }), null);
});

test('an update under way comes before the offer', () => {
  assert.equal(updateGreyReason(updating, none), 'updating');
});

const refused = (rid, reason) => ({ tp: 'evt:ota-refused', cp: 'display', rid, reason });

test("the display's refusal of this page's request is taken with its reason", () => {
  for (const reason of ['updating', 'process', 'autotune', 'nothing']) {
    assert.equal(updateRefusal(refused('r1', reason), 'r1'), reason);
  }
  assert.equal(updateRefusal(refused('r1', 'something new'), 'r1'), 'other');
  assert.equal(updateRefusal({ tp: 'evt:ota-refused', rid: 'r1' }, 'r1'), 'other');
});

test("a refusal of another client's request is not this page's", () => {
  assert.equal(updateRefusal(refused('r2', 'process'), 'r1'), null);
  assert.equal(updateRefusal(refused('', 'process'), null), null);
  assert.equal(updateRefusal(refused(undefined, 'process'), undefined), null);
});
