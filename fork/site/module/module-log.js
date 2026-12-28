// Reads the name and password of the module's own Wi-Fi from its log over Web
// Serial. The firmware prints it each time it opens that network
// (Controller::startAccessPoint() in src/display/core/Controller.cpp): right
// after a start with no home Wi-Fi saved, about 12 s after a start whose home
// Wi-Fi does not answer, and not at all once it has joined.

const BAUD_RATE = 115200;
const RESET_MS = 100;
// A start, the 12 s it waits for the home Wi-Fi, and some room.
const TIMEOUT_MS = 60000;

// The reset garbles the line for a moment; the port recovers from these and gets a new reader.
const PASSING_ERRORS = new Set(['BreakError', 'BufferOverrunError', 'FramingError', 'ParityError']);

const COLOUR = /\u001b\[[0-9;]*m/g;

/** Takes the log in pieces and returns the outcome once a line decides it, else null. */
export function createLogParser() {
  let rest = '';
  let inAccessPoint = false;
  let ssid = '';

  function parseLine(line) {
    if (line.includes('WiFi Access Point started')) {
      inAccessPoint = true;
      return null;
    }
    if (inAccessPoint) {
      ssid = /\bSSID: +(.+)$/.exec(line)?.[1] ?? ssid;
      const password = /\bPassword: (.+)$/.exec(line)?.[1];
      // A reset can garble the name's line: without it the page asks to try again.
      if (ssid && password === '<open network>') return { kind: 'open', ssid };
      if (ssid && password) return { kind: 'password', ssid, password };
    }
    return /\bConnected to .+ with IP address /.test(line) ? { kind: 'joined' } : null;
  }

  return text => {
    const lines = (rest + text).split('\n');
    rest = lines.pop();
    for (const line of lines) {
      const outcome = parseLine(line.replace(COLOUR, '').replace(/\r$/, ''));
      if (outcome) return outcome;
    }
    return null;
  };
}

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

// On these boards RTS alone pulls the chip's reset; DTR stays off, or it would start in download mode.
async function restartModule(port) {
  await port.setSignals({ dataTerminalReady: false, requestToSend: true });
  await sleep(RESET_MS);
  await port.setSignals({ dataTerminalReady: false, requestToSend: false });
}

/**
 * Restarts the module and follows its log on a port that is not open yet.
 * Resolves to `{ kind }`: `password` (with `ssid` and `password`), `open` (with
 * `ssid`, the network has no password), `joined` (it is on the home Wi-Fi), `timeout` (a log, but
 * none of these) or `silent` (nothing came).
 */
export async function readAccessPoint(port, { timeoutMs = TIMEOUT_MS } = {}) {
  const parse = createLogParser();
  const decoder = new TextDecoder();
  let reader = null;
  let timedOut = false;
  let received = false;

  await port.open({ baudRate: BAUD_RATE });
  const timer = setTimeout(() => {
    timedOut = true;
    reader?.cancel().catch(() => {});
  }, timeoutMs);
  try {
    await restartModule(port);
    while (!timedOut && port.readable) {
      reader = port.readable.getReader();
      try {
        for (;;) {
          const { value, done } = await reader.read();
          if (done) break;
          received = true;
          const outcome = parse(decoder.decode(value, { stream: true }));
          if (outcome) {
            await reader.cancel();
            return outcome;
          }
        }
      } catch (error) {
        if (!PASSING_ERRORS.has(error?.name)) throw error;
      } finally {
        reader.releaseLock();
        reader = null;
      }
    }
    if (!timedOut) throw new Error('The module was disconnected.');
    return { kind: received ? 'timeout' : 'silent' };
  } finally {
    clearTimeout(timer);
    await port.close().catch(() => {});
  }
}
