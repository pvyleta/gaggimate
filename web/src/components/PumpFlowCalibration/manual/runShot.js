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

/**
 * Runs one calibration profile on the machine as the Bluetooth-scale tool does: save and select the profile, brew
 * mode, start, wait for the end. Then, unlike that tool, Standby; then put the previous profile back and delete the
 * calibration profile, so that the machine is never left on it.
 *
 * Returns { stop, done }. stop() ends the run early. done resolves to { stopped, shot }: shot is the parsed shot log
 * when `record` is set and the run was not stopped, else null. It rejects with an Error whose message is for the user.
 */
export function startCalibrationShot(apiService, { profile, record, log }) {
  const listeners = [];
  let stopRequested = false;
  let activated = false;
  let ended = false; // the module reported the process active and then no longer
  let brewModeSet = false;
  let endWait = null; // { resolve, reject } while waiting for the end of the process
  let savedId = null;
  let savedWake = null;

  const listen = (type, handler) => listeners.push([type, apiService.on(type, handler)]);
  const detach = () => {
    for (const [type, id] of listeners) apiService.off(type, id);
    listeners.length = 0;
  };

  const stop = () => {
    if (stopRequested) return;
    stopRequested = true;
    if (!activated) return;
    apiService.send({ tp: 'req:process:deactivate' });
    const wait = endWait;
    setTimeout(() => wait?.resolve(), STOP_GRACE_MS);
  };

  const waitForEnd = () =>
    new Promise((resolve, reject) => {
      let sawActive = false;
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
        if (!Object.prototype.hasOwnProperty.call(m, 'process')) return;
        const active = m.process?.a === 1;
        if (active) sawActive = true;
        if (sawActive && !active) {
          ended = true;
          endWait?.resolve();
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

  const run = async () => {
    const selected = machine.value.status.selectedProfileId;
    const previousProfileId = selected && !CALIBRATION_IDS.has(selected) ? selected : null;
    try {
      await apiService.request({ tp: 'req:profiles:save', profile });
      await apiService.request({ tp: 'req:profiles:select', id: profile.id });
      apiService.send({ tp: 'req:change-mode', mode: MODE_BREW });
      brewModeSet = true;
      await new Promise(r => setTimeout(r, POST_MODE_SETTLE_MS));

      const preIds = record ? new Set((await fetchShotIndex()).map(e => e.id)) : null;
      if (stopRequested) return { stopped: true, shot: null };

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
      if (stopRequested || !record) return { stopped: stopRequested, shot: null };

      log(t`Shot finished. Waiting for it to be saved to history...`, 'ok');
      const shotId = await waitForSavedShot(preIds);
      log(t`Downloading shot #${shotId}`);
      const shot = await fetchAndParseShot(shotId, msg => log(msg, 'warn'));
      return { stopped: false, shot };
    } finally {
      detach();
      // A failed wait (timeout, lost connection) may leave the pump running.
      if (activated && !ended) apiService.send({ tp: 'req:process:deactivate' });
      // Standby after every run, whatever the mode was before: brew mode would heat the boiler to the restored
      // profile's temperature while the owner weighs the water.
      if (brewModeSet) apiService.send({ tp: 'req:change-mode', mode: MODE_STANDBY });
      await restore(previousProfileId);
    }
  };

  return { stop, done: run() };
}
