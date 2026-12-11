// Whether a web UI tool that runs the pump (the pump calibrations, Cool the boiler) may start, and whether the process
// the module reports is the tool's own run. No I/O and no Lingui, so the host tests can import it.
//
// The module runs one process at a time and ignores a start while one is active. A tool that started anyway would
// take the running process for its own: its Stop would end it, and its end would switch the machine to Standby. Only
// telemetry frames carry `process` ({ a: 1 } while active, `l` the brew phase's name), every 500 ms, so the web UI can
// learn of a process started on the machine a moment late; the phase name tells such a process from the tool's run.

export const START_BLOCK = Object.freeze({ DISCONNECTED: 'disconnected', BUSY: 'busy' });

export const processActive = status => status?.process?.a === 1;

// Why a run may not start now, or null. With the socket down the module's state is unknown, so nothing starts; a
// process still reported active, even one that is ending, blocks until a frame says it has ended.
export function startBlock(state) {
  if (!state?.connected) return START_BLOCK.DISCONNECTED;
  if (processActive(state.status)) return START_BLOCK.BUSY;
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

// The module's label for a brew or grind process that has finished while the module still reports it active: a brew
// that stops on a weight stays so for a few seconds while the last drops are counted.
const FINISHED_LABEL = 'Finished';

// What one evt:status frame says about a run of `profile`: 'own' while that run is active, 'other' while another
// process is, 'ending' while a finished process is still reported active, 'idle' while none is, and null for a frame
// without the process key (state-only frames). 'ending' is never 'other': taking the tail of the run's own process
// for another one would leave the machine in Brew mode, heating, after the run.
export function processInFrame(message, profile) {
  if (!Object.prototype.hasOwnProperty.call(message, 'process')) return null;
  if (message.process?.a !== 1) return 'idle';
  if (message.process.l === FINISHED_LABEL) return 'ending';
  return isOwnProcess(message.process, profile) ? 'own' : 'other';
}
