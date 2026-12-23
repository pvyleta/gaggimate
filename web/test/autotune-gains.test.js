import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import test from 'node:test';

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
