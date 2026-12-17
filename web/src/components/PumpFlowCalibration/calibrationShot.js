import { signal } from '@preact/signals';
import { machine } from '../../services/ApiService.js';
import { WARNING_LEVEL, activeWarnings, parseWarningStates } from '../../utils/warnings.js';
import { RUN_PROFILE_ID, SETUP_PROFILE_ID } from '../../utils/kitchenScaleCalibration.js';
import { START_BLOCK, processInFrame, startBlock } from '../../utils/machineProcess.js';
import { fetchAndParseShot, fetchShotIndex } from './api.js';
import {
  MODE_BREW,
  MODE_STANDBY,
  POST_MODE_SETTLE_MS,
  SHOT_END_TIMEOUT_MS,
  SHOT_SAVED_POLL_DELAY_MS,
  SHOT_SAVED_POLL_RETRIES,
} from './constants.js';
import { CALIBRATION_PROFILE_ID } from './profile.js';
import { t } from '@lingui/core/macro';

// The profiles these runs create and delete: never one to put back.
const CALIBRATION_IDS = new Set([CALIBRATION_PROFILE_ID, SETUP_PROFILE_ID, RUN_PROFILE_ID]);
// A stop sent before the module reported the process active may never show one; end the wait after this.
const STOP_GRACE_MS = 3000;
// The module refused the start for these Error-level warnings, and a run does not override them: it would pump the tank
// dry.
const WARNINGS_NOT_OVERRIDDEN = new Set(['water']);

// One run at a time across the tools: a second one started during the first one's set-up or clean-up would select its
// own profile under the first one's start, or start on the profile the first one just put back.
const runInProgress = signal(false);

// Why a run may not start now, or null; reactive, for the tools' start buttons.
export const calibrationBlock = () => startBlock(machine.value, runInProgress.value);

// The text for a run refused at its start; also shown beside the disabled start button.
export function startBlockText(block) {
  switch (block) {
    case START_BLOCK.DISCONNECTED:
      return t`Not connected to the machine`;
    case START_BLOCK.TOOL_RUNNING:
      return t`Another calibration run is in progress.`;
    case START_BLOCK.NOT_READY:
      return t`The machine is not ready.`;
    case START_BLOCK.BUSY:
      return t`Another process is running on the machine. Start again when it has ended.`;
    default:
      return null;
  }
}

export const otherProcessText = () =>
  t`A process started on the machine at the same moment, so this run did not start. That process was left running.`;

export const leftToOtherText = () =>
  t`Another process was running on the machine, so this run left it running and did not put the machine in Standby.`;

// The profile to put back after a run: the selected one, unless it is a calibration profile (a run that could not put
// the previous one back left it selected); then `earlier`, the one an earlier run would have put back, if any.
export function profileToRestore(selected, earlier = null) {
  if (selected && !CALIBRATION_IDS.has(selected)) return selected;
  return earlier && !CALIBRATION_IDS.has(earlier) ? earlier : null;
}

/**
 * Runs a calibration profile on the machine: save and select the profile, brew mode, start, wait for the end; then
 * Standby, put the previous profile back and delete the calibration profile, so that the machine is never left on it.
 *
 * It never takes over another process: it does not start while the module reports one active or while the socket is
 * down, and it checks again before it changes the mode and before it starts the process. A process the module reports
 * that is not this run's (by its phase label) ends the run's wait, and is then neither stopped nor put in Standby.
 *
 * Options: `profile` to run; `record` to fetch the shot log; `log(message, tone)` for the user; `onStep(step)`, called
 * as the run reaches 'save', 'select', 'brew', 'snapshot' (recorded runs), 'start', 'download' (recorded runs), then
 * in its clean-up 'standby' or 'left-to-other' (brew mode was set: Standby is sent, or held back for another
 * process), 'restore' and 'delete'; `keepShotAfterOther`, for a scale that weighs during the shot, so that water
 * another process pumps later does not change the result; `fallbackProfileId`, see profileToRestore().
 *
 * Returns { stop, done }. stop() ends the run early. done resolves, after the clean-up, to { stopped, shot,
 * leftToOther }. leftToOther is set when another process was reported during the run or at its end: Standby was then
 * not sent, and the machine is still running that process. shot is the parsed shot log when `record` is set and the
 * run was not stopped, and, unless `keepShotAfterOther` is set, no other process followed this run's; else null. It
 * rejects with an Error whose message is for the user: the run's own error, else the first error of a clean-up step,
 * whose other steps still run.
 */
export function startCalibrationShot(
  apiService,
  { profile, record, log, onStep = () => {}, keepShotAfterOther = false, fallbackProfileId = null },
) {
  const listeners = [];
  let stopRequested = false;
  let activated = false;
  let own = false; // the module reported this run's process active
  let ended = false; // ... and then no longer
  let other = false; // the module reported another process active
  let stopSent = false;
  let brewModeSet = false;
  let endWait = null; // { resolve, reject } while waiting for the end of the process
  let savedId = null;
  let savedWake = null;
  let leftToOther = false;

  const listen = (type, handler) => listeners.push([type, apiService.on(type, handler)]);
  const detach = () => {
    for (const [type, id] of listeners) apiService.off(type, id);
    listeners.length = 0;
  };

  const sendStop = () => {
    if (stopSent) return;
    stopSent = true;
    apiService.send({ tp: 'req:process:deactivate' });
  };

  // Until the module reports this run's process, a deactivate could end another one: the stop waits for that report.
  const stop = () => {
    if (stopRequested) return;
    stopRequested = true;
    if (!activated) return;
    const wait = endWait;
    if (own && !ended) {
      // With the socket down the send throws; the clean-up sends the stop again.
      try {
        sendStop();
      } catch {
        stopSent = false;
      }
    }
    setTimeout(() => wait?.resolve(), STOP_GRACE_MS);
  };

  const waitForEnd = () =>
    new Promise((resolve, reject) => {
      const timer = setTimeout(
        () => reject(new Error(t`Timeout waiting for shot to finish (5min).`)),
        SHOT_END_TIMEOUT_MS,
      );
      const settle = fn => value => {
        clearTimeout(timer);
        endWait = null;
        fn(value);
      };
      endWait = { resolve: settle(resolve), reject: settle(reject) };
      // Error-level warnings (e.g. still heating) park the start behind a confirmation only Home shows.
      listen('evt:brew:confirm', m => {
        // Not this run's start: the module ignored it while the other process ran.
        if (other) return;
        const active = activeWarnings(parseWarningStates(m.warn));
        const blocking = active
          .filter(w => w.level === WARNING_LEVEL.ERROR && WARNINGS_NOT_OVERRIDDEN.has(w.key))
          .map(w => w.label);
        if (blocking.length) {
          const reasons = blocking.join(', ');
          endWait?.reject(new Error(t`The run did not start: ${reasons}.`));
          try {
            apiService.send({ tp: 'req:brew:confirm:cancel' });
          } catch {
            // The confirmation then stays on the machine's screen; the run has failed either way.
          }
          return;
        }
        const warnings = active.map(w => w.label).join(', ') || t`unknown`;
        log(t`Starting despite warnings: ${warnings}`, 'warn');
        apiService.send({ tp: 'req:process:activate', ignoreWarnings: true });
      });
      listen('evt:brew:confirm:cancel', () =>
        endWait?.reject(new Error(t`Shot start was cancelled on the machine.`)),
      );
      listen('evt:status', m => {
        const seen = processInFrame(m, profile);
        if (seen === null) return;
        if (seen === 'own') {
          own = true;
          if (stopRequested) sendStop();
          return;
        }
        if (seen === 'other') other = true;
        if (own) {
          // Only one process runs at a time: another one, or none, means this run's has ended.
          ended = true;
          endWait?.resolve();
        } else if (other) {
          // The start was ignored because that process was already running.
          endWait?.reject(new Error(otherProcessText()));
        }
      });
    });

  // The index entry lands after extended recording: take the saved event, poll index.bin as fallback.
  const waitForSavedShot = async preIds => {
    for (let attempt = 1; attempt <= SHOT_SAVED_POLL_RETRIES; attempt++) {
      if (savedId !== null) return savedId;
      const fresh = (await fetchShotIndex())
        .filter(e => !preIds.has(e.id))
        .sort((a, b) => b.timestamp - a.timestamp);
      if (fresh.length) return fresh[0].id;
      if (attempt === SHOT_SAVED_POLL_RETRIES) break;
      await new Promise(resolve => {
        const timer = setTimeout(resolve, SHOT_SAVED_POLL_DELAY_MS);
        savedWake = () => {
          clearTimeout(timer);
          resolve();
        };
      });
      savedWake = null;
    }
    throw new Error(t`New shot did not appear in history — was it cancelled?`);
  };

  const restore = async previousProfileId => {
    onStep('restore');
    try {
      let target = previousProfileId;
      if (!target) {
        // Never leave the machine on the profile we are about to delete.
        const list = await apiService.request({ tp: 'req:profiles:list', minimal: true });
        target = list.profiles?.find(p => !CALIBRATION_IDS.has(p.id))?.id;
      }
      if (target) {
        await apiService.request({ tp: 'req:profiles:select', id: target });
      } else {
        log(t`No other profile found to switch back to.`, 'warn');
      }
    } catch (e) {
      const message = e.message;
      log(t`Could not restore previous profile: ${message}`, 'warn');
    }
    onStep('delete');
    try {
      await apiService.request({ tp: 'req:profiles:delete', id: profile.id });
    } catch (e) {
      const message = e.message;
      log(t`Could not delete calibration profile: ${message}`, 'warn');
    }
  };

  // Before each step that would end or take over a running process; the requests before it give the module's reports
  // time to arrive. Synchronous up to the send that follows, so nothing can slip in between.
  const checkStillFree = () => {
    if (startBlock(machine.value) === START_BLOCK.BUSY) {
      other = true;
      throw new Error(otherProcessText());
    }
  };

  // The steps up to the end of the process and, when recorded, its shot log.
  const runShot = async () => {
    onStep('save');
    await apiService.request({ tp: 'req:profiles:save', profile });
    onStep('select');
    await apiService.request({ tp: 'req:profiles:select', id: profile.id });
    // req:change-mode deactivates whatever process is running.
    checkStillFree();
    onStep('brew');
    apiService.send({ tp: 'req:change-mode', mode: MODE_BREW });
    brewModeSet = true;
    await new Promise(r => setTimeout(r, POST_MODE_SETTLE_MS));

    let preIds = null;
    if (record) {
      onStep('snapshot');
      preIds = new Set((await fetchShotIndex()).map(e => e.id));
    }
    if (stopRequested) return { stopped: true, shot: null };
    onStep('start');
    checkStillFree();

    // Subscribe before activating so a fast a:0→1→0 transition can't slip past the listener.
    const end = waitForEnd();
    if (record) {
      listen('evt:history-shot-saved', m => {
        if (typeof m.id !== 'number' || preIds.has(m.id)) return;
        savedId = m.id;
        savedWake?.();
      });
    }
    activated = true;
    apiService.send({ tp: 'req:process:activate' });
    await end;
    if (stopRequested || !record || (other && !keepShotAfterOther)) {
      return { stopped: stopRequested, shot: null };
    }

    log(t`Shot finished. Waiting for it to be saved to history...`, 'ok');
    const shotId = await waitForSavedShot(preIds);
    onStep('download');
    log(t`Downloading shot #${shotId}`);
    const shot = await fetchAndParseShot(shotId, msg => log(msg, 'warn'));
    return { stopped: false, shot };
  };

  // ApiService.send() throws while the socket is down. Such a throw must not skip the steps after it, nor replace the
  // run's own error: each send is guarded, and the first error is returned.
  const cleanUp = async previousProfileId => {
    let firstError = null;
    const guardedSend = (message, failed) => {
      try {
        apiService.send(message);
      } catch (e) {
        const reason = e.message;
        log(failed(reason), 'warn');
        firstError ??= e;
      }
    };
    detach();
    // Either would end another process: one reported at any time during the run, or the one reported now.
    leftToOther = other || processInFrame(machine.value.status, profile) === 'other';
    // A failed wait (timeout, lost connection) may leave the pump running.
    if (activated && !ended && !leftToOther) {
      guardedSend({ tp: 'req:process:deactivate' }, reason => t`Could not stop the run: ${reason}`);
    }
    // Brew mode would keep the boiler at the restored profile's temperature with nobody brewing.
    if (brewModeSet && !leftToOther) {
      onStep('standby');
      guardedSend(
        { tp: 'req:change-mode', mode: MODE_STANDBY },
        reason => t`Could not put the machine in Standby: ${reason}`,
      );
    } else if (brewModeSet) {
      onStep('left-to-other');
    }
    await restore(previousProfileId);
    return firstError;
  };

  const run = async () => {
    // Refused before anything on the machine changes; nothing to put back.
    const block = calibrationBlock();
    if (block) throw new Error(startBlockText(block));
    runInProgress.value = true;
    try {
      const previousProfileId = profileToRestore(
        machine.value.status.selectedProfileId,
        fallbackProfileId,
      );
      let result;
      try {
        result = await runShot();
      } catch (e) {
        await cleanUp(previousProfileId);
        throw e;
      }
      const cleanUpError = await cleanUp(previousProfileId);
      if (cleanUpError) throw cleanUpError;
      return result;
    } finally {
      runInProgress.value = false;
    }
  };

  // leftToOther is read after run()'s clean-up has set it.
  return { stop, done: run().then(result => ({ ...result, leftToOther })) };
}
