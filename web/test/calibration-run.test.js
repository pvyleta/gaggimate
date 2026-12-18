// The calibration run (startCalibrationShot()) against a fake socket: it must not start, stop or put in Standby a
// process that is not its own, and its clean-up must run to the end.
import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test, { beforeEach } from 'node:test';
import { CALIBRATION_PROFILE } from '../src/components/PumpFlowCalibration/profile.js';

// The run's Vite-only imports (Lingui macros, the app's socket state) are stubbed for plain Node, and its waits shortened.
const stubs = {
  '@lingui/core/macro':
    'export const t = (strings, ...values) => String.raw({ raw: strings }, ...values);',
  '../services/ApiService.js':
    'export const machine = { get value() { return globalThis.testMachine; } };',
  // Warnings arrive in the test already parsed, as { key, level, label }.
  './warnings.js': [
    'export const WARNING_LEVEL = { IGNORE: 0, WARN: 1, ERROR: 2 };',
    'export const parseWarningStates = raw => raw ?? [];',
    'export const activeWarnings = states => states.filter(s => s.level > 0);',
  ].join('\n'),
  '../components/PumpFlowCalibration/api.js': [
    'export const fetchShotIndex = async () => globalThis.testShotIndex;',
    'export const fetchAndParseShot = async id => ({ id, samples: [] });',
  ].join('\n'),
  '../components/PumpFlowCalibration/constants.js': [
    'export const MODE_STANDBY = 0;',
    'export const MODE_BREW = 1;',
    'export const POST_MODE_SETTLE_MS = 20;',
    'export const SHOT_END_TIMEOUT_MS = 300;',
    'export const SHOT_SAVED_POLL_DELAY_MS = 10;',
    'export const SHOT_SAVED_POLL_RETRIES = 3;',
  ].join('\n'),
};
registerHooks({
  resolve(specifier, context, next) {
    if (
      Object.hasOwn(stubs, specifier) &&
      context.parentURL?.endsWith('/utils/calibrationRun.js')
    ) {
      return {
        url: `data:text/javascript,${encodeURIComponent(stubs[specifier])}`,
        shortCircuit: true,
      };
    }
    return next(specifier, context);
  },
});

const { startCalibrationShot } = await import('../src/utils/calibrationRun.js');

const MODE_STANDBY = 0;
const profile = CALIBRATION_PROFILE;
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
  shotSaved(id) {
    this.emit({ tp: 'evt:history-shot-saved', id });
  }
  // ApiService.send() throws while the socket is down; request() too, but these tests keep it up to see the steps.
  down = false;
  send(message) {
    if (this.down) throw new Error('WebSocket is not connected');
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
  globalThis.testShotIndex = [];
  api = new FakeApi();
});

function start() {
  const steps = [];
  const logs = [];
  const run = startCalibrationShot(api, {
    profile,
    log: (msg, tone) => logs.push([msg, tone]),
    onStep: step => steps.push(step),
  });
  return { run, steps, logs };
}

// The run's process is reported, ends, and its shot is saved.
function runToEnd(id = 1) {
  api.status(own);
  api.status(null);
  api.shotSaved(id);
}

test('a run does not start while the socket is down', async () => {
  globalThis.testMachine.connected = false;
  const { run } = start();
  await assert.rejects(run.done, /Not connected to the machine/);
  assert.deepEqual(api.sent, []);
});

test('a run does not start while a process is reported active, and takes no step', async () => {
  globalThis.testMachine.status.process = shot;
  const { run, steps } = start();
  await assert.rejects(run.done, /Another process is running on the machine/);
  assert.deepEqual(steps, []);
  assert.deepEqual(api.sent, []);
});

test('a run does not start while the machine is not ready, and changes nothing', async () => {
  globalThis.testMachine.status.system = { state: 'autotuning' };
  const { run } = start();
  await assert.rejects(run.done, /The machine is not ready/);
  assert.deepEqual(api.sent, []);
});

test('a process reported while the profile is saved stops the run before the mode changes', async () => {
  api.onRequest = m => {
    if (m.tp === 'req:profiles:select' && m.id === profile.id) api.status(shot);
  };
  const { run } = start();
  await assert.rejects(run.done, /A process started on the machine at the same moment/);
  assert.deepEqual(api.types(), [
    'req:profiles:save',
    'req:profiles:select',
    'req:profiles:select',
    'req:profiles:delete',
  ]);
  assert.equal(api.sent[2].id, 'daily', 'the previous profile is put back');
});

test('a machine that stops being ready during the set-up gets no mode change', async () => {
  api.onRequest = m => {
    if (m.tp === 'req:profiles:select' && m.id === profile.id) {
      globalThis.testMachine.status.system = { state: 'updating' };
    }
  };
  const { run } = start();
  await assert.rejects(run.done, /The machine is not ready/);
  assert.deepEqual(api.types(), [
    'req:profiles:save',
    'req:profiles:select',
    'req:profiles:select',
    'req:profiles:delete',
  ]);
});

test('a process reported while the mode settles is neither started over, stopped nor put in Standby', async () => {
  const { run } = start();
  await until(() => api.types().includes('mode 1'));
  api.status(shot);
  await assert.rejects(run.done, /A process started on the machine at the same moment/);
  const types = api.types();
  assert.ok(!types.includes('req:process:activate'));
  assert.ok(!types.includes('req:process:deactivate'));
  assert.ok(!types.includes(`mode ${MODE_STANDBY}`));
});

test('a Stop during the set-up changes no mode and puts the profile back', async () => {
  api.onRequest = m => {
    if (m.tp === 'req:profiles:select' && m.id === profile.id) run.stop();
  };
  const { run, steps } = start();
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.deepEqual(steps, ['save', 'select', 'restore', 'delete']);
  assert.deepEqual(api.types(), [
    'req:profiles:save',
    'req:profiles:select',
    'req:profiles:select',
    'req:profiles:delete',
  ]);
});

test('a process the start lost to is left running, even when Stop is pressed', async () => {
  const { run } = start();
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
  const { run } = start();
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

test('a Stop pressed before the machine reports the run waits for that report', async () => {
  const { run } = start();
  await until(() => activated(api));
  run.stop();
  assert.ok(!api.types().includes('req:process:deactivate'));
  api.status(own);
  assert.ok(api.types().includes('req:process:deactivate'));
  api.status(null);
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.ok(api.types().includes(`mode ${MODE_STANDBY}`));
});

test('a run goes through every step in order and gives its shot', async () => {
  globalThis.testShotIndex = [{ id: 3, timestamp: 1 }];
  const { run, steps } = start();
  await until(() => activated(api));
  api.status(own);
  api.status(null);
  api.shotSaved(4);
  // A shot that was in the history before the run is not the run's.
  api.shotSaved(3);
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

test('a run that ended keeps its shot when another process follows, and leaves that one running', async () => {
  const { run, steps } = start();
  await until(() => activated(api));
  api.status(own);
  api.status(shot);
  api.shotSaved(9);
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

test('a run whose process never ends is stopped and put in Standby after the timeout', async () => {
  const { run } = start();
  await until(() => activated(api));
  api.status(own);
  await assert.rejects(run.done, /Timeout waiting for shot to finish/);
  assert.deepEqual(api.types().slice(-4), [
    'req:process:deactivate',
    `mode ${MODE_STANDBY}`,
    'req:profiles:select',
    'req:profiles:delete',
  ]);
});

test('with its own profile selected, a run puts back the profile an earlier run put back', async () => {
  globalThis.testMachine.status.selectedProfileId = 'espresso';
  const first = start();
  await until(() => activated(api));
  runToEnd(1);
  await first.run.done;

  // As after a run whose restore failed.
  globalThis.testMachine.status.selectedProfileId = profile.id;
  api = new FakeApi();
  const second = start();
  await until(() => activated(api));
  runToEnd(2);
  await second.run.done;
  assert.deepEqual(api.sent.at(-2), { tp: 'req:profiles:select', id: 'espresso' });
});

test("with another tool's profile selected, a run puts back the profile an earlier run put back", async () => {
  globalThis.testMachine.status.selectedProfileId = 'espresso';
  const first = start();
  await until(() => activated(api));
  runToEnd(1);
  await first.run.done;

  globalThis.testMachine.status.selectedProfileId = 'boiler-cooling';
  api = new FakeApi();
  const second = start();
  await until(() => activated(api));
  runToEnd(2);
  await second.run.done;
  assert.deepEqual(api.sent.at(-2), { tp: 'req:profiles:select', id: 'espresso' });
});

test("a send that throws in the clean-up skips no step and leaves the run's own error", async () => {
  const { run, steps, logs } = start();
  await until(() => activated(api));
  api.down = true;
  api.emit({ tp: 'evt:brew:confirm:cancel' });
  await assert.rejects(run.done, /Shot start was cancelled on the machine/);
  assert.deepEqual(steps.slice(-3), ['standby', 'restore', 'delete']);
  assert.deepEqual(api.types().slice(-2), ['req:profiles:select', 'req:profiles:delete']);
  const warnings = logs.filter(([, tone]) => tone === 'warn').map(([msg]) => msg);
  assert.deepEqual(warnings, [
    'Could not stop the run: WebSocket is not connected',
    'Could not put the machine in Standby: WebSocket is not connected',
  ]);
});

test('a run that went well keeps its result when Standby cannot be sent', async () => {
  const { run, logs } = start();
  await until(() => activated(api));
  api.down = true;
  runToEnd(5);
  assert.deepEqual(await run.done, {
    stopped: false,
    shot: { id: 5, samples: [] },
    leftToOther: false,
  });
  assert.deepEqual(api.types().slice(-2), ['req:profiles:select', 'req:profiles:delete']);
  assert.deepEqual(logs.at(-1), [
    'Could not put the machine in Standby: WebSocket is not connected',
    'warn',
  ]);
});

test('a Stop pressed while the socket is down does not throw, and the run still ends', async () => {
  const { run } = start();
  await until(() => activated(api));
  api.status(own);
  api.down = true;
  assert.doesNotThrow(() => run.stop());
  api.down = false;
  api.status(null);
  assert.deepEqual(await run.done, { stopped: true, shot: null, leftToOther: false });
  assert.ok(api.types().includes(`mode ${MODE_STANDBY}`));
});

test('a second run does not start while the first one is in progress, even before its process', async () => {
  const first = start();
  const second = start();
  await assert.rejects(second.run.done, /Another run is in progress/);
  await until(() => activated(api));
  runToEnd();
  await first.run.done;
  const third = start();
  await until(() => api.types().filter(t => t === 'req:process:activate').length === 2);
  api.status(own);
  third.run.stop();
  api.status(null);
  await third.run.done;
});

test('the start is confirmed over a warning, but not over a low water tank', async () => {
  const { run, logs } = start();
  await until(() => activated(api));
  api.emit({ tp: 'evt:brew:confirm', warn: [{ key: 'temperature', level: 2, label: 'Hot' }] });
  assert.deepEqual(api.sent.at(-1), { tp: 'req:process:activate', ignoreWarnings: true });
  assert.deepEqual(logs, [['Starting despite warnings: Hot', 'warn']]);
  api.emit({
    tp: 'evt:brew:confirm',
    warn: [
      { key: 'water', level: 2, label: 'Water tank low' },
      { key: 'temperature', level: 2, label: 'Hot' },
    ],
  });
  await assert.rejects(run.done, /The run did not start: Water tank low\./);
  const types = api.types();
  assert.equal(types.filter(t => t === 'req:process:activate').length, 2);
  assert.ok(types.includes('req:brew:confirm:cancel'));
});

test('a low water tank at the Warn level does not stop the start', async () => {
  const { run } = start();
  await until(() => activated(api));
  api.emit({
    tp: 'evt:brew:confirm',
    warn: [
      { key: 'water', level: 1, label: 'Water tank low' },
      { key: 'temperature', level: 2, label: 'Hot' },
    ],
  });
  assert.deepEqual(api.sent.at(-1), { tp: 'req:process:activate', ignoreWarnings: true });
  runToEnd();
  await run.done;
});
