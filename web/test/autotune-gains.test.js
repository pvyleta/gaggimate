import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import {
  pidFields,
  withAutotunePid,
  withoutUneditedPid,
} from '../src/pages/Settings/settingsForm.js';

test('autotuned gains replace the old ones in a loaded form and keep unsaved edits', () => {
  const form = { pid: '58.397,1.027,249.055', kf: '0', targetSteamTemp: '150' };
  assert.deepEqual(withAutotunePid(form, '30.056,0.334,138.830,0.735'), {
    pid: '30.056,0.334,138.830',
    kf: '0.735',
    loadedPid: '30.056,0.334,138.830,0.735',
    targetSteamTemp: '150',
  });
});

test('a form that has not loaded, or a result without gains, is left as it is', () => {
  const empty = {};
  assert.equal(withAutotunePid(empty, '30.056,0.334,138.830,0.735'), empty);
  const form = { pid: '58.397,1.027,249.055', kf: '0' };
  assert.equal(withAutotunePid(form, undefined), form);
});

test('gains that were not edited are left out of a save, however old the form is', () => {
  const form = { ...pidFields('58.397,1.027,249.055,0'), targetSteamTemp: '150' };
  assert.deepEqual(withoutUneditedPid(form), { targetSteamTemp: '150' });
});

test('edited gains are saved, without the form copy of the loaded ones', () => {
  const loaded = pidFields('58.397,1.027,249.055,0');
  assert.deepEqual(withoutUneditedPid({ ...loaded, kf: '0.5' }), {
    pid: '58.397,1.027,249.055',
    kf: '0.5',
  });
  assert.deepEqual(withoutUneditedPid({ ...loaded, pid: '30,0.3,138' }), {
    pid: '30,0.3,138',
    kf: '0',
  });
});

// The same fingerprint as machineProfileHash() in MachineProfiles.cpp: sorted keys, no spaces, 8 bytes of SHA-256.
const sorted = value =>
  value && typeof value === 'object' && !Array.isArray(value)
    ? Object.fromEntries(
        Object.keys(value)
          .sort()
          .map(key => [key, sorted(value[key])]),
      )
    : value;
const fingerprint = id => {
  const file = new URL(`../src/data/machineProfiles/${id}.json`, import.meta.url);
  const profile = JSON.parse(readFileSync(file, 'utf8'));
  return createHash('sha256')
    .update(JSON.stringify(sorted(profile)))
    .digest('hex')
    .slice(0, 16);
};

// The module saves this fingerprint when a profile is applied. When it changes, the web UI asks for a reload, and a
// reload writes the profile's PID gains over autotuned ones (T-28). If upstream changes one of these profiles, tell the
// owner before updating the value here.
test('the Gaggia Classic profiles keep the fingerprints that saved references carry', () => {
  assert.equal(fingerprint('gaggia-classic'), '0e634b902d8ae98b');
  assert.equal(fingerprint('gaggia-classic-pro'), 'b86ea8e756398d72');
});
