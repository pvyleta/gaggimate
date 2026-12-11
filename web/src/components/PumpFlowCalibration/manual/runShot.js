import { machine } from '../../../services/ApiService.js';
import { activeWarnings, parseWarningStates } from '../../../utils/warnings.js';
import { RUN_PROFILE_ID, SETUP_PROFILE_ID } from '../../../utils/manualPumpCalibration.js';
import { fetchAndParseShot, fetchShotIndex } from '../api.js';
import {
  MODE_BREW,
  POST_MODE_SETTLE_MS,
  SHOT_END_TIMEOUT_MS,
  SHOT_SAVED_POLL_DELAY_MS,
  SHOT_SAVED_POLL_RETRIES,
} from '../constants.js';
import { CALIBRATION_PROFILE_ID } from '../profile.js';
import { COOLING_PROFILE_ID } from '../../../utils/boilerCooling.js';
import { START_BLOCK, processInFrame, startBlock } from '../../../utils/machineProcess.js';
import { t } from '@lingui/core/macro';

// The profiles these runs create and delete: never one to put back.
const CALIBRATION_IDS = new Set([
  CALIBRATION_PROFILE_ID,
  SETUP_PROFILE_ID,
  RUN_PROFILE_ID,
  COOLING_PROFILE_ID,
]);
// A stop sent before the module reported the process active may never show one; end the wait after this.
const STOP_GRACE_MS = 3000;
const MODE_STANDBY = 0;

// The text for a run refused at its start: shown by the cards too, beside their disabled start buttons.
export function startBlockText(block) {
  if (block === START_BLOCK.DISCONNECTED) return t`Not connected to the machine`;
  if (block === START_BLOCK.BUSY)
    return t`Another process is running on the machine. Start again when it has ended.`;
  return null;
}

export const otherProcessText = () =>
  t`A process started on the machine at the same moment, so this run did not start. That process was left running.`;

// For a run that ended with another process reported: the run sent neither its stop nor Standby.
export const leftToOtherText = () =>
  t`Another process was running on the machine, so this run left it running and did not put the machine in Standby.`;

/**
 * Runs one calibration profile on the machine as the Bluetooth-scale tool does: save and select the profile, brew
 * mode, start, wait for the end. Then, unlike that tool, Standby; then put the previous profile back and delete the
 * calibration profile, so that the machine is never left on it.
 *
 * It never takes over another process: it does not start while the module reports one active or while the socket is
 * down, and it checks again before it changes the mode and before it starts the process. A process the module reports
 * that is not this run's (by its phase name) ends the run's wait, and is then neither stopped nor put in Standby.
 *
 * Returns { stop, done }. stop() ends the run early. done resolves to { stopped, shot, leftToOther }. leftToOther is
 * set when another process was reported during the run or at its end: Standby was then not sent, and the machine is
 * still running that process. shot is the parsed shot log when `record` is set, the run was not stopped and no other
 * process followed this run's (that one may have pumped water into the jug), else null. It rejects with an Error whose
 * message is for the user.
 */
export function startCalibrationShot(apiService, { profile, record, log }) {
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
    if (own && !ended) sendStop();
    const wait = endWait;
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
        const labels = activeWarnings(parseWarningStates(m.warn)).map(w => w.label);
        const warnings = labels.join(', ') || t`unknown`;
        log(t`Starting despite warnings: ${warnings}`, 'warn');
        apiService.send({ tp: 'req:process:activate', ignoreWarnings: true });
      });
      listen('evt:brew:confirm:cancel', () =>
        endWait?.reject(new Error(t`Shot start was cancelled on the machine.`)),
      );
      listen('evt:status', m => {
        // State-only frames carry no process key; only telemetry frames say whether it's active.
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
    try {
      let profileToRestore = previousProfileId;
      if (!profileToRestore) {
        // Never leave the machine on the profile we are about to delete.
        const list = await apiService.request({ tp: 'req:profiles:list', minimal: true });
        profileToRestore = list.profiles?.find(p => !CALIBRATION_IDS.has(p.id))?.id;
      }
      if (profileToRestore) {
        await apiService.request({ tp: 'req:profiles:select', id: profileToRestore });
      } else {
        log(t`No other profile found to switch back to.`, 'warn');
      }
    } catch (e) {
      const message = e.message;
      log(t`Could not restore previous profile: ${message}`, 'warn');
    }
    try {
      await apiService.request({ tp: 'req:profiles:delete', id: profile.id });
    } catch (e) {
      const message = e.message;
      log(t`Could not delete calibration profile: ${message}`, 'warn');
    }
  };

  // Before each step that would end or take over a running process; the requests before it give the module's reports
  // time to arrive. Synchronous up to the send that follows, so nothing can slip in between here.
  const checkStillFree = () => {
    if (startBlock(machine.value) === START_BLOCK.BUSY) {
      other = true;
      throw new Error(otherProcessText());
    }
  };

  const run = async () => {
    // Refused before anything on the machine changes; nothing to put back.
    const block = startBlock(machine.value);
    if (block) throw new Error(startBlockText(block));
    const selected = machine.value.status.selectedProfileId;
    const previousProfileId = selected && !CALIBRATION_IDS.has(selected) ? selected : null;
    try {
      await apiService.request({ tp: 'req:profiles:save', profile });
      await apiService.request({ tp: 'req:profiles:select', id: profile.id });
      // The module ends a running process when the mode changes.
      checkStillFree();
      apiService.send({ tp: 'req:change-mode', mode: MODE_BREW });
      brewModeSet = true;
      await new Promise(r => setTimeout(r, POST_MODE_SETTLE_MS));

      const preIds = record ? new Set((await fetchShotIndex()).map(e => e.id)) : null;
      if (stopRequested) return { stopped: true, shot: null };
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
      if (stopRequested || !record || other) return { stopped: stopRequested, shot: null };

      log(t`Shot finished. Waiting for it to be saved to history...`, 'ok');
      const shotId = await waitForSavedShot(preIds);
      log(t`Downloading shot #${shotId}`);
      const shot = await fetchAndParseShot(shotId, msg => log(msg, 'warn'));
      return { stopped: false, shot };
    } finally {
      detach();
      // Either would end another process: one reported at any time during the run, or the one reported now.
      leftToOther = other || processInFrame(machine.value.status, profile) === 'other';
      // A failed wait (timeout, lost connection) may leave the pump running.
      if (activated && !ended && !leftToOther) apiService.send({ tp: 'req:process:deactivate' });
      // Standby after every run, whatever the mode was before: brew mode would heat the boiler to the restored
      // profile's temperature while the owner weighs the water.
      if (brewModeSet && !leftToOther)
        apiService.send({ tp: 'req:change-mode', mode: MODE_STANDBY });
      await restore(previousProfileId);
    }
  };

  // Read after run()'s finally has decided on Standby.
  return { stop, done: run().then(result => ({ ...result, leftToOther })) };
}
