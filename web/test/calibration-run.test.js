// The run sequence the kitchen-scale calibration and Cool the boiler share (runShot.js), against a fake socket: it must
// not start, stop or put in Standby a process that is not its own.
import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test, { beforeEach } from 'node:test';
import { coolingProfile } from '../src/utils/boilerCooling.js';

// runShot's Vite-only imports (Lingui macros, the app's socket state) are stubbed for plain Node, and its waits shortened.
const stubs = {
  '@lingui/core/macro':
    'export const t = (strings, ...values) => String.raw({ raw: strings }, ...values);',
  '../../../services/ApiService.js':
    'export const machine = { get value() { return globalThis.testMachine; } };',
  '../../../utils/warnings.js':
    'export const activeWarnings = () => []; export const parseWarningStates = () => ({});',
  '../api.js':
    'export const fetchShotIndex = async () => []; export const fetchAndParseShot = async () => null;',
  '../constants.js': [
    'export const MODE_BREW = 1;',
    'export const POST_MODE_SETTLE_MS = 20;',
    'export const SHOT_END_TIMEOUT_MS = 5000;',
    'export const SHOT_SAVED_POLL_DELAY_MS = 10;',
    'export const SHOT_SAVED_POLL_RETRIES = 3;',
  ].join('\n'),
};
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

const { startCalibrationShot } = await import(
  '../src/components/PumpFlowCalibration/manual/runShot.js'
);

const MODE_STANDBY = 0;
const profile = coolingProfile();
const own = { a: 1, l: profile.phases[0].name };
const shot = { a: 1, s: 'infusion', l: 'Preinfusion' };

// A socket that answers every request at once and records what was sent.
class FakeApi {
  sent = [];
  listeners = {};
  onRequest = () => {};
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
    globalThis.testMachine = {
      ...globalThis.testMachine,
      status: { ...globalThis.testMachine.status, process },
    };
    this.emit({ tp: 'evt:status', ct: 60, process });
  }
  send(message) {
    this.sent.push(message);
  }
  async request(message) {
    this.sent.push(message);
    this.onRequest(message);
    if (message.tp === 'req:profiles:list') return { profiles: [{ id: 'daily' }] };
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
    status: { process: null, selectedProfileId: 'daily' },
  };
  api = new FakeApi();
});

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
