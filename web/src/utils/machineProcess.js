// Whether a web UI tool that runs its own profile on the machine (the pump-flow calibration) may start, and whether
// the process the module reports is that tool's run. No I/O and no Lingui, so the node tests can import it.
//
// The module runs one process at a time and ignores a start while one is active. A tool that started anyway would
// take the running process for its own: its stop would end it, and its mode changes would too. Only telemetry frames
// carry `process` ({ a: 1 } while active, `l` the current phase's label), every 500 ms, so the web UI learns of a
// process started on the machine a moment late; the phase label tells such a process from the tool's run.

export const START_BLOCK = Object.freeze({
  DISCONNECTED: 'disconnected',
  TOOL_RUNNING: 'tool-running',
  NOT_READY: 'not-ready',
  BUSY: 'busy',
});

export const processActive = status => status?.process?.a === 1;

// Why a run may not start now, or null. With the socket down the module's state is unknown, so nothing starts.
// `toolRunning`: a tool's run is between its first request and the end of its clean-up, when the module may report no
// process yet or any more. While the module is not ready (starting, updating, autotuning, in error) it ignores a start.
// A process still reported active, even one that is ending, blocks until a frame says it has ended.
export function startBlock(state, toolRunning = false) {
  if (!state?.connected) return START_BLOCK.DISCONNECTED;
  if (toolRunning) return START_BLOCK.TOOL_RUNNING;
  const system = state.status?.system?.state;
  if (system && system !== 'ready') return START_BLOCK.NOT_READY;
  if (processActive(state.status)) return START_BLOCK.BUSY;
  return null;
}

// A brew process reports the label of its current phase; the tools' profiles use labels no other profile has.
export function isOwnProcess(process, profile) {
  return (
    process?.a === 1 &&
    typeof process.l === 'string' &&
    profile.phases.some(phase => phase.name === process.l)
  );
}

// What one evt:status frame says about a run of `profile`: 'own' while that run is active, 'other' while another
// process is, 'idle' while none is, and null for a frame without the process key (state-only frames).
export function processInFrame(message, profile) {
  if (!Object.prototype.hasOwnProperty.call(message, 'process')) return null;
  if (message.process?.a !== 1) return 'idle';
  return isOwnProcess(message.process, profile) ? 'own' : 'other';
}
