import assert from 'node:assert/strict';
import { test } from 'node:test';

import { createLogParser, readAccessPoint } from '../module-log.js';

const prefix = '[  2514][I][Controller.cpp:712] startAccessPoint(): [Controller] ';
const accessPoint = password =>
  ['========', '  WiFi Access Point started', '  SSID:     GaggiMate-1A2B', `  Password: ${password}`]
    .map(line => `${prefix}${line}\r\n`)
    .join('');
const joined = `${prefix}Connected to Home with IP address 192.0.2.7\r\n`;

/** A serial port that sends `chunks` (strings or errors) once the module has been restarted. */
function mockPort(chunks, { endless = true } = {}) {
  const queue = [...chunks];
  const port = { signals: [], opened: null, closed: false, readable: null };
  const source = {
    pull(controller) {
      const next = queue.shift();
      if (next instanceof Error) {
        // As in the browser: a line error leaves a new stream to read, a lost device none.
        port.readable = next.name === 'NetworkError' ? null : newStream();
        controller.error(next);
      } else if (next !== undefined) {
        controller.enqueue(new TextEncoder().encode(next));
      } else if (!endless) {
        port.readable = null;
        controller.close();
      }
    },
  };
  // Nothing is taken from the queue before the reader asks for it.
  const newStream = () => new ReadableStream(source, { highWaterMark: 0 });
  port.open = async options => {
    port.opened = options;
    port.readable = newStream();
  };
  port.setSignals = async signals => port.signals.push(signals);
  port.close = async () => {
    assert.ok(!port.readable?.locked, 'the reader is released before the port closes');
    port.closed = true;
  };
  return port;
}

const named = name => Object.assign(new Error(name), { name });

test('finds the password in a log cut anywhere', () => {
  const log = `boot\r\n${accessPoint('aB3dE6gH9k')}`;
  for (let cut = 0; cut < log.length; cut++) {
    const parse = createLogParser();
    const outcome = parse(log.slice(0, cut)) ?? parse(log.slice(cut));
    assert.deepEqual(outcome, { kind: 'password', ssid: 'GaggiMate-1A2B', password: 'aB3dE6gH9k' });
  }
});

test('keeps spaces in a password the user set, and drops colour codes', () => {
  const parse = createLogParser();
  assert.equal(parse(`\u001b[0;32m${accessPoint('my pass: word ')}`).password, 'my pass: word ');
  assert.equal(createLogParser()(accessPoint('abcdefgh\u001b[0m')).password, 'abcdefgh');
});

test('ignores a password outside the access point block', () => {
  assert.equal(createLogParser()('Password: other\r\n'), null);
});

test('tells an open network and a joined home Wi-Fi apart', () => {
  assert.deepEqual(createLogParser()(accessPoint('<open network>')), { kind: 'open', ssid: 'GaggiMate-1A2B' });
  assert.deepEqual(createLogParser()(joined), { kind: 'joined' });
});

test('gives no password without the name of its network', () => {
  const garbled = log => log.replace('SSID:', 'S\u0000ID:');
  assert.equal(createLogParser()(garbled(accessPoint('aB3dE6gH9k'))), null);
  assert.equal(createLogParser()(garbled(accessPoint('<open network>'))), null);
});

test('restarts the module, reads the password and closes the port', async () => {
  const port = mockPort(['boot\r\n', accessPoint('aB3dE6gH9k')]);
  assert.deepEqual(await readAccessPoint(port), { kind: 'password', ssid: 'GaggiMate-1A2B', password: 'aB3dE6gH9k' });
  assert.deepEqual(port.opened, { baudRate: 115200 });
  assert.deepEqual(port.signals, [
    { dataTerminalReady: false, requestToSend: true },
    { dataTerminalReady: false, requestToSend: false },
  ]);
  assert.ok(port.closed);
});

test('reads on after the line errors of a reset', async () => {
  const port = mockPort([named('BreakError'), named('FramingError'), accessPoint('aB3dE6gH9k')]);
  assert.equal((await readAccessPoint(port)).kind, 'password');
  assert.ok(port.closed);
});

test('gives up after the timeout, with or without a log', async () => {
  const silent = mockPort([]);
  assert.deepEqual(await readAccessPoint(silent, { timeoutMs: 150 }), { kind: 'silent' });
  assert.ok(silent.closed);
  assert.deepEqual(await readAccessPoint(mockPort(['boot\r\n']), { timeoutMs: 150 }), { kind: 'timeout' });
});

test('reports a module that is unplugged, and closes the port', async () => {
  const lost = mockPort([named('NetworkError')]);
  await assert.rejects(readAccessPoint(lost), { name: 'NetworkError' });
  assert.ok(lost.closed);
  await assert.rejects(readAccessPoint(mockPort(['boot\r\n'], { endless: false })), /disconnected/);
});
