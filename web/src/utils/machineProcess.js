// Whether a web UI tool that runs the pump (the pump calibrations, Cool the boiler, Tube fill) may start, and whether the process
// the module reports is the tool's own run. No I/O and no Lingui, so the host tests can import it.
//
// The module runs one process at a time and ignores a start while one is active. A tool that started anyway would
// take the running process for its own: its Stop would end it, and its end would switch the machine to Standby. Only
// telemetry frames carry `process` ({ a: 1 } while active, `l` the brew phase's name), every 500 ms, so the web UI can
// learn of a process started on the machine a moment late; the phase name tells such a process from the tool's run.

export const START_BLOCK = Object.freeze({
  DISCONNECTED: 'disconnected',
  STEAM: 'steam',
  BUSY: 'busy',
  NOT_READY: 'not-ready',
});

export const MODE_STEAM = 2;

export const processActive = status => status?.process?.a === 1;

// Why a run may not start now, or null. With the socket down the module's state is unknown, so nothing starts; a
// process still reported active, even one that is ending, blocks until a frame says it has ended. In Steam mode the module keeps
// a steam process active while the boiler is hot, so waiting for its end does not help: the mode has to change first,
// by hand, or by the run itself where it leaves Steam mode (`fromSteam`).
// Unless its system state is ready (an error, an update, an autotune, no link to the controller), the module ignores both
// the mode change and the start.
export function startBlock(state, { fromSteam = false } = {}) {
  if (!state?.connected) return START_BLOCK.DISCONNECTED;
  if (state.status?.mode === MODE_STEAM) {
    if (!fromSteam) return START_BLOCK.STEAM;
    // A flush runs in Steam mode too. It reports its phase, the steam process none.
    if (processActive(state.status) && state.status.process.l) return START_BLOCK.BUSY;
  } else if (processActive(state.status)) return START_BLOCK.BUSY;
  const system = state.status?.system;
  if (system && system.state !== 'ready') return START_BLOCK.NOT_READY;
  return null;
}

// A brew process reports the name of its current phase; the tools' profiles use names no other profile has.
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
