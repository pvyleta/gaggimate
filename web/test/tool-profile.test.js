// When the web UI says that a pump tool's profile was left selected, and which profile it offers instead.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';

import {
    CALIBRATION_PROFILE
} from '../src/components/PumpFlowCalibration/profile.js';
import {runProfile, setupProfile} from '../src/utils/manualPumpCalibration.js';
import {
    leftOverProfile,
    profileToPutBack,
    TOOL_PROFILE_IDS
} from '../src/utils/toolProfile.js';
import {tubeFillProfile} from '../src/utils/tubeFill.js';

const state = (status = {}, connected = true) => ({
    connected,
    status : {selectedProfileId : 'tube-fill', process : null, ...status},
});

test('the module cleans up after the same profiles', () => {
  const header = readFileSync(
    new URL('../../fork/display/ToolRunCleanup.h', import.meta.url),
    'utf8',
  );
  const [, list] = /PROFILE_IDS\[\] = \{([^}]+)\}/.exec(header);
  assert.deepEqual(
    [...list.matchAll(/"([^"]+)"/g)].map(m => m[1]),
    [...TOOL_PROFILE_IDS],
  );
});

test("every tool's profile counts as left over while nothing runs", () => {
    for (const {id} of [CALIBRATION_PROFILE,
                        setupProfile(1),
                        runProfile(9, 30),
                        tubeFillProfile(),
    ]) {
        assert.equal(leftOverProfile(state({selectedProfileId : id}), 0), id);
    }
    assert.equal(
        leftOverProfile(state({process : {a : 0, l : 'Finished'}}), 0),
        'tube-fill',
        'an ended process',
    );
});

test('nothing is left over with another profile, a process, a run of this page or no connection', () => {
  assert.equal(leftOverProfile(state({ selectedProfileId: 'daily' }), 0), null);
  assert.equal(leftOverProfile(state({ selectedProfileId: null }), 0), null);
  assert.equal(
      leftOverProfile(state({process : {a : 1, l : 'Tube fill 1'}}), 0), null);
  assert.equal(leftOverProfile(state(), 1), null);
  assert.equal(leftOverProfile(state({}, false), 0), null);
});

const tool = {
    id : 'tube-fill',
    utility : true,
    favorite : true
};
const backflush = { id: 'flush', utility: true, favorite: true };
const plain = { id: 'plain' };
const daily = { id: 'daily', favorite: true };
const guest = { id: 'guest', favorite: true };

test('the profile from before the run is offered while it exists', () => {
  const profiles = [tool, backflush, plain, daily, guest];
  assert.equal(profileToPutBack(profiles, 'guest'), guest);
  assert.equal(profileToPutBack(profiles, 'flush'), backflush);
  assert.equal(profileToPutBack(profiles, 'deleted'), daily);
  assert.equal(profileToPutBack(profiles, 'tube-fill'), daily,
               "never a tool's own");
});

test('without it the first favorite is offered, else the first profile, never a utility', () => {
  assert.equal(profileToPutBack([tool, backflush, plain, daily, guest], null), daily);
  assert.equal(profileToPutBack([tool, backflush, plain], null), plain);
  assert.equal(profileToPutBack([tool, backflush], null), null);
  assert.equal(profileToPutBack([], 'daily'), null);
});
