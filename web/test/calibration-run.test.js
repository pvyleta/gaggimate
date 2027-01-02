// The run sequence the Bluetooth-scale and kitchen-scale calibrations and Tube fill share (runShot.js), against a
// fake socket: it must not start, stop or put in Standby a process that is not its own, and its clean-up must run to
// the end.
import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test, { beforeEach } from 'node:test';
import { signal } from '@preact/signals';
import { setupProfile } from '../src/utils/manualPumpCalibration.js';
import { previousProfile, toolRuns } from '../src/utils/toolProfile.js';

// runShot's Vite-only imports (Lingui macros, the app's socket state) are stubbed for plain Node, and its waits shortened.
const stubs = {
  '@lingui/core/macro':
    'export const t = (strings, ...values) => String.raw({ raw: strings }, ...values);',
  '../../../services/ApiService.js': 'export const machine = globalThis.testMachineSignal;',
  // As in warnings.js, which needs Vite for its icons.
  '../../../utils/warnings.js': [
    "const labels = { temperature: 'Hot' };",
    'export const parseWarningStates = raw =>',
    '  raw.map(w => ({ key: w.k, level: w.l ?? 0, active: w.a ?? true }));',
    'export const activeWarnings = states =>',
    '  states.filter(s => s.level > 0 && s.active).map(s => ({ ...s, label: labels[s.key] }));',
  ].join('\n'),
  '../api.js': [
    'export const fetchShotIndex = async () => globalThis.testShotIndex;',
    'export const fetchAndParseShot = async id => ({ id, samples: [] });',
  ].join('\n'),
  '../constants.js': [
    'export const MODE_BREW = 1;',
    'export const POST_MODE_SETTLE_MS = 20;',
    'export const SHOT_END_TIMEOUT_MS = 5000;',
    'export const SHOT_SAVED_POLL_DELAY_MS = 10;',
    'export const SHOT_SAVED_POLL_RETRIES = 3;',
    'export const START_STATE_TIMEOUT_MS = 60;',
    'export const START_TIMEOUT_MS = 100;',
  ].join('\n'),
};
const storage = new Map();
Object.defineProperty(globalThis, 'localStorage', {
  value: {
    getItem: key => storage.get(key) ?? null,
    setItem: (key, value) => storage.set(key, value),
    removeItem: key => storage.delete(key),
  },
});
const machineSignal = signal(null);
globalThis.testMachineSignal = machineSignal;
Object.defineProperty(globalThis, 'testMachine', {
  get: () => machineSignal.value,
  set: value => (machineSignal.value = value),
});
registerHooks({
  resolve(specifier, context, next) {
    if (Object.hasOwn(stubs, specifier) && context.parentURL?.includes('/PumpFlowCalibration/')) {
      return {
        url: `data:text/javascript,${encodeURIComponent(stubs[specifier])}`,
        shortCircuit: true,
      };
    }
    return next(specifier, context);
  },
});

const { profileToRestore, startCalibrationShot } = await import(
  '../src/components/PumpFlowCalibration/manual/runShot.js'
);

const MODE_STANDBY = 0;
const profile = setupProfile(1);
const own = { a: 1, l: profile.phases[0].name };
const shot = { a: 1, s: 'infusion', l: 'Preinfusion' };

const setStatus = patch => {
  globalThis.testMachine = {
    ...globalThis.testMachine,
    status: { ...globalThis.testMachine.status, ...patch },
  };
};

// A socket that answers every request at once and records what was sent. The app's state follows the selected profile
// and the mode, as the module reports them.
class FakeApi {
  sent = [];
  listeners = {};
  onRequest = () => {};
  profiles = [{ id: 'daily' }];
  refusals = {}; // { [request type]: the answer's error }
  on(type, listener) {
    const id = Math.random();
    (this.listeners[type] ??= new Map()).set(id, listener);
    return id;
  }
  off(type, id) {
    this.listeners[type]?.delete(id);
  }
  emit(message) {
    for (const listener of [...(this.listeners[message.tp]?.values() ?? [])]) listener(message);
  }
  // A telemetry frame: the app's state and the run's listener see the same process.
  status(process) {
    setStatus({ process });
    this.emit({ tp: 'evt:status', ct: 60, process });
  }
  // ApiService.send() and request() fail while the socket is down.
  down = false;
  unanswered = new Set(); // request types whose answer gets lost
  // `noticed`: the app knows; a socket can be closed already while the app still counts as connected.
  disconnect(noticed = true) {
    this.down = true;
    if (noticed) globalThis.testMachine = { ...globalThis.testMachine, connected: false };
  }
  // The module sends its slow state first, without the process, and then reports the process.
  reconnect(process, state = {}) {
    this.down = false;
    globalThis.testMachine = { ...globalThis.testMachine, connected: true };
    setStatus(state);
    this.emit({ tp: 'evt:status', ...state });
    this.status(process);
  }
  modeIgnored = false; // the module ignores a mode change while it is not ready
  send(message) {
    if (this.down) throw new Error('WebSocket is not connected');
    this.sent.push(message);
    if (message.tp === 'req:change-mode' && !this.modeIgnored) setStatus({ mode: message.mode });
  }
  async request(message) {
    if (this.down) throw new Error('WebSocket is not connected');
    this.sent.push(message);
    if (this.unanswered.has(message.tp)) return new Promise(() => {});
    const error = this.refusals[message.tp];
    if (error) return { error };
    if (message.tp === 'req:profiles:select') setStatus({ selectedProfileId: message.id });
    this.onRequest(message);
    if (message.tp === 'req:profiles:list') return { profiles: this.profiles };
    return {};
  }
  types() {
    return this.sent.map(m => (m.tp === 'req:change-mode' ? `mode ${m.mode}` : m.tp));
  }
}

async function until(predicate) {
  for (let i = 0; i < 200; i++) {
    if (predicate()) return;
    await new Promise(resolve => setTimeout(resolve, 5));
  }
  throw new Error('timed out');
}

const activated = api => api.types().includes('req:process:activate');
let api;

beforeEach(() => {
  globalThis.testMachine = {
    connected: true,
    status: { process: null, selectedProfileId: 'daily', mode: MODE_STANDBY },
  };
  globalThis.testShotIndex = [];
  storage.clear();
  api = new FakeApi();
});

// The Bluetooth-scale tool's options: a recorded run whose weight is in the shot itself.
function recordedRun(options = {}) {
  const steps = [];
  const logs = [];
  const run = startCalibrationShot(api, {
    profile,
    record: true,
    log: (msg, tone) => logs.push([msg, tone]),
    onStep: step => steps.push(step),
    keepShotAfterOther: true,
    ...options,
  });
  return { run, steps, logs };
}

test('a run does not start while the socket is down', async () => {
  globalThis.testMachine.connected = false;
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await assert.rejects(run.done, /Not connected to the machine/);
  assert.deepEqual(api.sent, []);
});

test('a run does not start while a process is reported active, and changes nothing', async () => {
  globalThis.testMachine.status.process = shot;
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await assert.rejects(run.done, /Another process is running on the machine/);
  assert.deepEqual(api.sent, []);
});

test('a process reported while the profile is saved stops the run before the mode changes', async () => {
  api.onRequest = m => {
    if (m.tp === 'req:profiles:select' && m.id === profile.id) api.status(shot);
  };
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await assert.rejects(run.done, /A process started on the machine at the same moment/);
  assert.deepEqual(api.types(), [
    'req:profiles:save',
    'req:profiles:select',
    'req:profiles:select',
    'req:profiles:delete',
  ]);
  assert.equal(api.sent[2].id, 'daily', 'the previous profile is put back');
});

test('a process reported while the mode settles is neither started over, stopped nor put in Standby', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => api.types().includes('mode 1'));
  api.status(shot);
  await assert.rejects(run.done, /A process started on the machine at the same moment/);
  const types = api.types();
  assert.ok(!types.includes('req:process:activate'));
  assert.ok(!types.includes('req:process:deactivate'));
  assert.ok(!types.includes(`mode ${MODE_STANDBY}`));
});

test('a process the start lost to is left running, even when Stop is pressed', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  run.stop();
  api.status(shot);
  await assert.rejects(run.done, /A process started on the machine at the same moment/);
  const types = api.types();
  assert.ok(!types.includes('req:process:deactivate'), types.join(', '));
  assert.ok(!types.includes(`mode ${MODE_STANDBY}`));
  assert.deepEqual(types.slice(-2), ['req:profiles:select', 'req:profiles:delete']);
});

test("the run's own process is stopped and the machine put in Standby", async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status(own);
  run.stop();
  assert.equal(api.types().filter(t => t === 'req:process:deactivate').length, 1);
  api.status({ a: 0, l: 'Finished' });
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  const types = api.types();
  assert.equal(types.filter(t => t === 'req:process:deactivate').length, 1);
  assert.ok(types.includes(`mode ${MODE_STANDBY}`));
});

test('a Stop pressed before the module reports the run waits for that report', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  run.stop();
  assert.ok(!api.types().includes('req:process:deactivate'));
  api.status(own);
  assert.ok(api.types().includes('req:process:deactivate'));
  api.status(null);
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.ok(api.types().includes(`mode ${MODE_STANDBY}`));
});

test('a run that ended on its own leaves a process started after it alone, and says so', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status(own);
  api.status(shot);
  assert.deepEqual(await run.done, { stopped: false, shot: null, leftToOther: true });
  const types = api.types();
  assert.ok(!types.includes('req:process:deactivate'));
  assert.ok(!types.includes(`mode ${MODE_STANDBY}`), 'Standby would end the new shot');
});

test('a run that ends with no other process is put in Standby, and says so', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  assert.deepEqual(await run.done, { stopped: false, shot: null, leftToOther: false });
  const types = api.types();
  assert.ok(!types.includes('req:process:deactivate'));
  assert.ok(types.includes(`mode ${MODE_STANDBY}`), types.join(', '));
});

test('a recorded run followed by another process gives no shot to measure', async () => {
  const run = startCalibrationShot(api, { profile, record: true, log: () => {} });
  await until(() => activated(api));
  api.status(own);
  api.status(shot);
  // Its water may be in the jug: not this run's measurement, so the run does not wait for its shot.
  assert.deepEqual(await run.done, { stopped: false, shot: null, leftToOther: true });
  assert.ok(!api.types().includes(`mode ${MODE_STANDBY}`));
});

test('a recorded run goes through every step in order and gives its shot', async () => {
  globalThis.testShotIndex = [{ id: 3, timestamp: 1 }];
  const { run, steps } = recordedRun();
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  api.emit({ tp: 'evt:history-shot-saved', id: 4 });
  // A shot that was in the history before the run is not the run's.
  api.emit({ tp: 'evt:history-shot-saved', id: 3 });
  assert.deepEqual(await run.done, {
    stopped: false,
    shot: { id: 4, samples: [] },
    leftToOther: false,
  });
  assert.deepEqual(steps, [
    'save',
    'select',
    'brew',
    'snapshot',
    'start',
    'download',
    'standby',
    'restore',
    'delete',
  ]);
  assert.deepEqual(api.types(), [
    'req:profiles:save',
    'req:profiles:select',
    'mode 1',
    'req:process:activate',
    `mode ${MODE_STANDBY}`,
    'req:profiles:select',
    'req:profiles:delete',
  ]);
  assert.equal(api.sent[5].id, 'daily', 'the previous profile is put back');
});

test('a run weighed in its shot keeps the shot when another process follows, without Standby', async () => {
  const { run, steps } = recordedRun();
  await until(() => activated(api));
  api.status(own);
  api.status(shot);
  api.emit({ tp: 'evt:history-shot-saved', id: 9 });
  assert.deepEqual(await run.done, {
    stopped: false,
    shot: { id: 9, samples: [] },
    leftToOther: true,
  });
  assert.deepEqual(steps.slice(-3), ['left-to-other', 'restore', 'delete']);
  const types = api.types();
  assert.ok(!types.includes('req:process:deactivate'));
  assert.ok(!types.includes(`mode ${MODE_STANDBY}`), 'Standby would end the new shot');
});

test('a recorded run refused at its start takes no step', async () => {
  globalThis.testMachine.status.process = shot;
  const { run, steps } = recordedRun();
  await assert.rejects(run.done, /Another process is running on the machine/);
  assert.deepEqual(steps, []);
  assert.deepEqual(api.sent, []);
});

test("with a tool's profile selected, the profile an earlier run would have put back is put back", async () => {
  globalThis.testMachine.status.selectedProfileId = 'pump-flow-calibration';
  const { run } = recordedRun({ fallbackProfileId: 'espresso' });
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  api.emit({ tp: 'evt:history-shot-saved', id: 1 });
  await run.done;
  assert.deepEqual(api.sent.at(-2), { tp: 'req:profiles:select', id: 'espresso' });
});

test('the profile to put back is remembered for the next page until it is back', async () => {
  const { run } = recordedRun({ record: false });
  assert.equal(toolRuns.value, 1);
  await until(() => activated(api));
  assert.equal(previousProfile(), 'daily');
  api.status(own);
  api.status(null);
  await run.done;
  assert.equal(previousProfile(), null);
  assert.equal(toolRuns.value, 0);
});

test('a profile that could not be put back stays remembered, and the next run puts it back', async () => {
  const first = recordedRun({ record: false });
  await until(() => activated(api));
  api.status(own);
  api.refusals['req:profiles:select'] = 'Profile not found';
  api.status(null);
  await first.run.done;
  assert.equal(previousProfile(), 'daily');

  api = new FakeApi();
  api.profiles = [{ id: 'other', favorite: true }, { id: 'daily' }];
  const second = recordedRun({ record: false });
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  await second.run.done;
  assert.equal(api.sent.at(-2).id, 'daily');
  assert.equal(previousProfile(), null);
});

test("the profile to put back is never one of the tools' own", () => {
  assert.equal(profileToRestore('daily', 'espresso'), 'daily');
  assert.equal(profileToRestore('pump-flow-calibration', 'espresso'), 'espresso');
  assert.equal(profileToRestore('tube-fill', null), null);
  assert.equal(profileToRestore(undefined, 'pump-flow-calibration'), null);
});

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
// Lets everything run that waits for no timer and no report.
const promisesRun = () => wait(0);
const STOP_WAITS =
  'The stop is waiting for the connection. To stop the run now, stop it at the machine.';
const RESTORE_WAITS = 'Restoring the previous profile is waiting for the connection.';
const CLEAN_UP = [`mode ${MODE_STANDBY}`, 'req:profiles:select', 'req:profiles:delete'];

// A run whose process the module reported, `elapsed` ms after its start.
async function ownRun(options = {}, elapsed = 0) {
  const started = recordedRun({ record: false, ...options });
  let settled = false;
  started.run.done.then(
    () => (settled = true),
    () => (settled = true),
  );
  await until(() => activated(api));
  api.status({ ...own, e: elapsed });
  const count = api.sent.length;
  return { ...started, settled: () => settled, later: () => api.types().slice(count) };
}

test('a Stop pressed while the connection is down is sent when it is back', async () => {
  const { run, logs, settled, later } = await ownRun();
  api.disconnect();
  run.stop();
  await until(() => logs.length > 0);
  assert.deepEqual(logs, [[STOP_WAITS, 'warn']]);
  // Longer than the wait for the end after a Stop that was sent (STOP_GRACE_MS).
  await wait(3200);
  assert.equal(settled(), false);
  assert.deepEqual(later(), []);

  api.reconnect({ ...own, e: 3300 });
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.deepEqual(later(), ['req:process:deactivate', ...CLEAN_UP]);
  assert.equal(api.sent.at(-2).id, 'daily');
  assert.equal(logs.length, 1);
});

test('the status from before the connection was lost decides nothing after a reconnect', async () => {
  const { run, later } = await ownRun();
  api.disconnect();
  run.stop();
  await promisesRun();
  api.down = false;
  globalThis.testMachine = { ...globalThis.testMachine, connected: true };
  api.emit({ tp: 'evt:status', m: 1 });
  await wait(20);
  assert.deepEqual(later(), []);
  api.status(shot);
  assert.equal((await run.done).leftToOther, true);
});

test('a run that ended while a Stop waited for the connection is only cleaned up after', async () => {
  const { run, later } = await ownRun();
  api.disconnect();
  run.stop();
  await promisesRun();
  api.reconnect({ a: 0, l: 'Finished' });
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.deepEqual(later(), CLEAN_UP);
});

test('without a new connection a Stop goes on waiting and sends nothing', async () => {
  const { run, settled, later, steps, logs } = await ownRun();
  api.disconnect();
  run.stop();
  run.stop();
  await wait(300);
  assert.equal(settled(), false);
  assert.deepEqual(later(), []);
  assert.deepEqual(steps, ['save', 'select', 'brew', 'start']);
  assert.equal(logs.length, 1);
  assert.equal(api.listeners['evt:status'].size, 1);
});

for (const [what, process] of [
  ['another process', shot],
  // It has run for 10 s, and this run was last seen 60 s ago.
  ["a later run of the tool's own profile", null],
]) {
  test(`a Stop that waited for the connection leaves ${what} running`, async t => {
    const { run, steps, later } = await ownRun({}, 2000);
    api.disconnect();
    run.stop();
    await promisesRun();
    t.mock.timers.enable({ apis: ['Date'], now: Date.now() + 60_000 });
    api.reconnect(process ?? { ...own, e: 10_000 });
    assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: true });
    assert.deepEqual(later(), ['req:profiles:select', 'req:profiles:delete']);
    assert.deepEqual(steps.slice(-3), ['left-to-other', 'restore', 'delete']);
  });
}

test('a run that went on for long without a connection is still stopped', async t => {
  const { run, later } = await ownRun({}, 2000);
  api.disconnect();
  run.stop();
  await promisesRun();
  t.mock.timers.enable({ apis: ['Date'], now: Date.now() + 60_000 });
  // The report is a second late.
  api.reconnect({ ...own, e: 61_000 });
  await run.done;
  assert.deepEqual(later(), ['req:process:deactivate', ...CLEAN_UP]);
});

for (const [what, state, sent] of [
  ['mode', { mode: 3 }, ['req:profiles:select', 'req:profiles:delete']],
  ['profile', { selectedProfileId: 'espresso' }, ['req:profiles:delete']],
]) {
  test(`a ${what} chosen at the machine while the connection was down stays`, async () => {
    const { run, later } = await ownRun();
    api.disconnect();
    run.stop();
    await promisesRun();
    api.reconnect(null, state);
    await assert.rejects(run.done, /was changed on the machine while the connection was down/);
    assert.deepEqual(later(), sent);
  });
}

test('a machine found in Standby with another profile only loses the profile of the run', async () => {
  const { run, later } = await ownRun();
  api.disconnect();
  run.stop();
  await promisesRun();
  api.reconnect(null, { mode: MODE_STANDBY, selectedProfileId: 'espresso' });
  assert.equal((await run.done).leftToOther, false);
  assert.deepEqual(later(), ['req:profiles:delete']);
});

test("a clean-up that waits for the connection skips no step and leaves the run's own error", async () => {
  const { run, steps, logs } = recordedRun();
  await until(() => activated(api));
  api.disconnect();
  api.emit({ tp: 'evt:brew:confirm:cancel' });
  await until(() => logs.length > 0);
  api.reconnect(null);
  await assert.rejects(run.done, /Shot start was cancelled on the machine/);
  assert.deepEqual(steps.slice(-3), ['standby', 'restore', 'delete']);
  assert.deepEqual(api.types().slice(-3), CLEAN_UP);
  assert.deepEqual(logs, [[STOP_WAITS, 'warn']]);
});

test('a run that ended just before the connection was lost is cleaned up when it is back', async () => {
  const { run, later, logs } = await ownRun();
  api.status(null);
  api.disconnect();
  await until(() => logs.length > 0);
  assert.deepEqual(logs, [[RESTORE_WAITS, 'warn']]);
  api.reconnect(null);
  assert.deepEqual(await run.done, { stopped: false, shot: null, leftToOther: false });
  assert.deepEqual(later(), CLEAN_UP);
});

test('a stop and Standby sent into a connection that was already dead are sent again', async () => {
  const { run, later } = await ownRun();
  // Nothing arrives and nothing is answered, but the app has not noticed yet.
  api.unanswered.add('req:profiles:select');
  run.stop();
  // The wait for the end after a Stop that was sent (STOP_GRACE_MS).
  await wait(3000);
  await until(() => later().includes('req:profiles:select'));
  api.disconnect();
  await promisesRun();
  api.unanswered.clear();
  const before = later().length;
  api.reconnect({ ...own, e: 3100 }, { mode: 1, selectedProfileId: profile.id });
  assert.equal((await run.done).stopped, true);
  assert.deepEqual(later().slice(before), ['req:process:deactivate', ...CLEAN_UP]);
});

test('once a report showed the run over, a clean-up cut off again speaks only of the restore', async () => {
  const { run, logs, later } = await ownRun();
  api.disconnect();
  run.stop();
  await until(() => logs.length > 0);
  // The run ended meanwhile, and the connection is lost again before the profile is back.
  api.unanswered.add('req:profiles:select');
  api.reconnect(null, { mode: 1, selectedProfileId: profile.id });
  await until(() => later().includes('req:profiles:select'));
  api.disconnect();
  await until(() => logs.length > 1);
  assert.deepEqual(logs, [
    [STOP_WAITS, 'warn'],
    [RESTORE_WAITS, 'warn'],
  ]);
  api.unanswered.clear();
  api.reconnect(null);
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.equal(api.sent.at(-2).id, 'daily');
});

test('a clean-up the connection keeps cutting off ends after five tries', async () => {
  const { run, settled, logs } = await ownRun();
  api.disconnect(false);
  run.stop();
  for (let i = 0; i < 4; i++) {
    await promisesRun();
    assert.equal(settled(), false);
    api.status(own);
  }
  await assert.rejects(run.done, /WebSocket is not connected/);
  assert.deepEqual(logs.at(-1), ['Could not stop the run: WebSocket is not connected', 'warn']);
  assert.equal(api.listeners['evt:status'].size, 0);
});

test('a Stop pressed while the socket is down does not throw, and the run still ends', async () => {
  const { run, later } = await ownRun();
  // The app has not noticed the closed socket yet.
  api.disconnect(false);
  assert.doesNotThrow(() => run.stop());
  api.reconnect(null);
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.deepEqual(later(), CLEAN_UP);
});

test('a run does not start in Steam mode or while the machine is not ready, and changes nothing', async () => {
  setStatus({ mode: 2, process: { a: 1 } });
  let run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await assert.rejects(run.done, /Leave Steam mode first/);
  setStatus({ mode: MODE_STANDBY, process: null, system: { state: 'error' } });
  run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await assert.rejects(run.done, /The machine is not ready/);
  assert.deepEqual(api.sent, []);
});

for (const [type, reason] of [
  ['req:profiles:save', 'Save failed'],
  ['req:profiles:select', 'Profile not found'],
]) {
  test(`a refused ${type} ends the run before the mode changes`, async () => {
    api.refusals[type] = reason;
    const { run, steps } = recordedRun();
    await assert.rejects(run.done, new RegExp(`did not take this run's profile \\(${reason}\\)`));
    const types = api.types();
    assert.ok(!types.includes('mode 1'), types.join(', '));
    assert.ok(!activated(api));
    assert.deepEqual(steps.slice(-2), ['restore', 'delete']);
  });
}

test('a refused restore or delete is logged like a failed one', async () => {
  const { run, logs } = recordedRun({ record: false });
  await until(() => activated(api));
  api.refusals = {
    'req:profiles:select': 'Profile not found',
    'req:profiles:delete': 'Delete failed',
  };
  api.status(own);
  api.status(null);
  await run.done;
  assert.deepEqual(logs, [
    ['Could not restore previous profile: Profile not found', 'warn'],
    ['Could not delete calibration profile: Delete failed', 'warn'],
  ]);
});

for (const [name, change] of [
  ['mode', { mode: 3 }],
  ['profile', { selectedProfileId: 'daily' }],
]) {
  test(`a ${name} changed on the machine while the mode settles starts nothing`, async () => {
    const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
    await until(() => api.types().includes('mode 1'));
    setStatus(change);
    await assert.rejects(run.done, /The mode or profile was changed on the machine/);
    assert.ok(!activated(api));
    assert.deepEqual(api.types().slice(-3), [
      `mode ${MODE_STANDBY}`,
      'req:profiles:select',
      'req:profiles:delete',
    ]);
  });
}

test('a mode change the module ignored because it is no longer ready starts nothing', async () => {
  api.modeIgnored = true;
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => api.types().includes('mode 1'));
  setStatus({ system: { state: 'waiting' } });
  await assert.rejects(run.done, /The machine is not ready/);
  assert.ok(!activated(api));
});

test('a mode reported late still starts the run', async () => {
  api.modeIgnored = true;
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => api.types().includes('mode 1'));
  setTimeout(() => setStatus({ mode: 1 }), 40);
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  assert.equal((await run.done).stopped, false);
});

test('a start the module ignores ends the run after the start timeout, through the clean-up', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status(null);
  await wait(120);
  api.status(null);
  await assert.rejects(run.done, /The machine did not start the run/);
  assert.deepEqual(api.types().slice(-3), [
    `mode ${MODE_STANDBY}`,
    'req:profiles:select',
    'req:profiles:delete',
  ]);
});

for (const [brewGuard, reason] of [
  [{ hold: 'warm-up', limit: 98 }, /boost warm-up holds runs/],
  [{ hold: 'too-hot', limit: 98 }, /The machine did not start the run/], // a run without the valve is never held for heat
]) {
  test(`a start the module refuses gives the reason it can (${brewGuard.hold})`, async () => {
    const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
    await until(() => activated(api));
    setStatus({ brewGuard });
    api.status(null);
    await wait(120);
    api.status(null);
    await assert.rejects(run.done, reason);
  });
}

test('a refused run that opens the valve names the brew limit', async () => {
  const valveProfile = {
    ...profile,
    phases: profile.phases.map(phase => ({ ...phase, valve: 1 })),
  };
  const run = startCalibrationShot(api, { profile: valveProfile, record: false, log: () => {} });
  await until(() => activated(api));
  setStatus({ brewGuard: { hold: 'too-hot', limit: 98 } });
  api.status(null);
  await wait(120);
  api.status(null);
  await assert.rejects(run.done, /the boiler is above 98 °C/);
});

test('the start timeout does not end a run that may be going on', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  // No frame at all: the connection may be down while the module runs the process.
  await wait(120);
  // A confirmation request starts the run again, and its time with it.
  api.emit({ tp: 'evt:brew:confirm', warn: [] });
  api.status(null);
  api.status(own);
  await wait(120);
  api.status(null);
  assert.deepEqual(await run.done, { stopped: false, shot: null, leftToOther: false });
});

test('a Stop pressed while nothing was started yet ends the run without a start', async () => {
  let prepared;
  let run = startCalibrationShot(api, {
    profile,
    record: false,
    log: () => {},
    prepare: () => new Promise(resolve => (prepared = resolve)),
  });
  run.stop();
  prepared();
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.deepEqual(api.sent, []);

  api.onRequest = m => m.tp === 'req:profiles:save' && run.stop();
  run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.ok(!api.types().includes('mode 1'));
  assert.deepEqual(api.types().slice(-2), ['req:profiles:select', 'req:profiles:delete']);
});

test('a run whose preparation fails changes nothing on the machine', async () => {
  const { run, steps } = recordedRun({
    prepare: async () => {
      throw new Error('Reading settings timed out.');
    },
  });
  await assert.rejects(run.done, /Reading settings timed out/);
  assert.deepEqual(steps, []);
  assert.deepEqual(api.sent, []);
});

test("a confirmation for a start that is not this run's is left alone", async () => {
  const { run } = recordedRun();
  await until(() => activated(api));
  const confirm = {
    tp: 'evt:brew:confirm',
    warn: [{ k: 'temperature', l: 2, a: true }],
  };
  api.status(own);
  api.status(null);
  const sent = api.sent.length;
  api.emit(confirm);
  assert.equal(api.sent.length, sent);
  api.emit({ tp: 'evt:history-shot-saved', id: 4 });
  assert.equal((await run.done).stopped, false);
});

test('a Stop pressed before the confirmation cancels it instead of starting', async () => {
  const { run } = recordedRun();
  await until(() => activated(api));
  run.stop();
  api.emit({
    tp: 'evt:brew:confirm',
    warn: [{ k: 'temperature', l: 2, a: true }],
  });
  assert.equal((await run.done).stopped, true);
  const types = api.types();
  assert.equal(types.filter(t => t === 'req:process:activate').length, 1);
  assert.ok(types.includes('req:brew:confirm:cancel'));
});

test('a later run of the same profile is not taken for this one', async () => {
  const { run } = recordedRun();
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  api.status(own);
  api.emit({ tp: 'evt:history-shot-saved', id: 4 });
  assert.equal((await run.done).leftToOther, true);
  assert.ok(!api.types().includes(`mode ${MODE_STANDBY}`));
});

test('a report that arrives late is still of this run', async t => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status({ ...own, e: 1000 });
  t.mock.timers.enable({ apis: ['Date'], now: Date.now() + 10_000 });
  api.status({ ...own, e: 1500 });
  run.stop();
  assert.ok(api.types().includes('req:process:deactivate'));
  api.status(null);
  assert.equal((await run.done).leftToOther, false);
});

test('a later run of the same profile is not taken for this one after a lost connection', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status({ ...own, e: 1000 });
  api.disconnect();
  // Started 10 s after the last report, and running for longer than this run had.
  const { now } = Date;
  Date.now = () => now() + 12_000;
  try {
    api.reconnect({ ...own, e: 2000 });
  } finally {
    Date.now = now;
  }
  run.stop();
  assert.equal((await run.done).leftToOther, true);
  assert.ok(!api.types().includes('req:process:deactivate'));
});

test('a run that goes on over a lost connection is still this run', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status({ ...own, e: 1000 });
  api.disconnect();
  api.reconnect({ ...own, e: 1500 });
  run.stop();
  assert.ok(api.types().includes('req:process:deactivate'));
  api.status(null);
  assert.equal((await run.done).leftToOther, false);
});

for (const [what, process, leftToOther] of [
  ['leaves another process running', shot, true],
  ["stops the run's own process", { ...own, e: 3300 }, false],
]) {
  test(`a Stop pressed after a reconnect waits for the first report and ${what}`, async () => {
    const { run, later } = await ownRun();
    api.disconnect();
    globalThis.testMachine = { ...globalThis.testMachine, connected: true };
    api.down = false;
    run.stop();
    assert.deepEqual(later(), []);
    api.status(process);
    assert.equal(later().includes('req:process:deactivate'), !leftToOther);
    if (!leftToOther) api.status(null);
    assert.equal((await run.done).leftToOther, leftToOther);
    assert.equal(later().includes('req:process:deactivate'), !leftToOther);
  });
}

test('a Stop pressed after a reconnect sends nothing as long as no report comes', async () => {
  const { run, settled, later } = await ownRun();
  api.disconnect();
  globalThis.testMachine = { ...globalThis.testMachine, connected: true };
  api.down = false;
  run.stop();
  // Longer than the wait for the end after a Stop (STOP_GRACE_MS).
  await wait(3100);
  assert.equal(settled(), false);
  assert.deepEqual(later(), []);
  api.status(shot);
  assert.equal((await run.done).leftToOther, true);
  assert.ok(!later().includes('req:process:deactivate'));
});

test('a profile chosen while the connection was down stays, also without a Stop', async () => {
  const { run, later } = await ownRun();
  api.disconnect();
  api.reconnect(null, { mode: MODE_STANDBY, selectedProfileId: 'espresso' });
  assert.deepEqual(await run.done, { stopped: false, shot: null, leftToOther: false });
  assert.deepEqual(later(), ['req:profiles:delete']);
});

test('a run that ended while the connection was down is cleaned up, also without a Stop', async () => {
  const { run, later } = await ownRun();
  api.disconnect();
  api.reconnect(null);
  await run.done;
  assert.deepEqual(later(), CLEAN_UP);
});

test('a start that cannot be sent leaves no wait behind', async t => {
  const clears = t.mock.method(globalThis, 'clearTimeout');
  const send = api.send.bind(api);
  api.send = message => {
    if (message.tp === 'req:process:activate') throw new Error('WebSocket is not connected');
    send(message);
  };
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await assert.rejects(run.done, /WebSocket is not connected/);
  assert.equal(clears.mock.callCount(), 1);
});

test('a report with less elapsed time is of another run', async () => {
  const run = startCalibrationShot(api, { profile, record: false, log: () => {} });
  await until(() => activated(api));
  api.status({ ...own, e: 1500 });
  api.status({ ...own, e: 200 });
  assert.equal((await run.done).leftToOther, true);
  assert.ok(!api.types().includes('req:process:deactivate'));
});

test('a Stop pressed while the shot is saved gives no shot', async () => {
  const { run } = recordedRun();
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  await new Promise(resolve => setTimeout(resolve, 5));
  run.stop();
  api.emit({ tp: 'evt:history-shot-saved', id: 4 });
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
});
