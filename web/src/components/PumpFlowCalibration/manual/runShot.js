import { effect } from '@preact/signals';
import { machine } from '../../../services/ApiService.js';
import { activeWarnings, parseWarningStates } from '../../../utils/warnings.js';
import { isToolProfile, rememberPreviousProfile, toolRuns } from '../../../utils/toolProfile.js';
import { fetchAndParseShot, fetchShotIndex } from '../api.js';
import {
  MODE_BREW,
  POST_MODE_SETTLE_MS,
  SHOT_END_TIMEOUT_MS,
  SHOT_SAVED_POLL_DELAY_MS,
  SHOT_SAVED_POLL_RETRIES,
  START_STATE_TIMEOUT_MS,
  START_TIMEOUT_MS,
} from '../constants.js';
import { deleteProfile, restoreFailed, restoreProfile } from './putBack.js';
import {
  MODE_STEAM,
  START_BLOCK,
  processActive,
  processInFrame,
  startBlock,
} from '../../../utils/machineProcess.js';
import { t } from '@lingui/core/macro';

// A stop sent before the module reported the process active may never show one; end the wait after this.
const STOP_GRACE_MS = 3000;
const START_STATE_POLL_MS = 100;
const MODE_STANDBY = 0;
// A clean-up cut off by a lost connection starts again with the next one; a link that keeps dropping ends it.
const CLEAN_UP_TRIES = 5;
// How much later than this run's last report a process may seem to have started and still be this run: the first report
// after a reconnect may arrive late.
const SAME_RUN_MARGIN_MS = 5000;

// The text for a run refused at its start: shown by the cards too, beside their disabled start buttons.
export function startBlockText(block) {
  if (block === START_BLOCK.DISCONNECTED) return t`Not connected to the machine`;
  if (block === START_BLOCK.BUSY)
    return t`Another process is running on the machine. Start again when it has ended.`;
  if (block === START_BLOCK.STEAM) return t`Leave Steam mode first.`;
  if (block === START_BLOCK.NOT_READY) return t`The machine is not ready. The Dashboard shows why.`;
  return null;
}

// Why the module ignored a start, where its status says: it refuses a run without a reply. The brew limit holds only a
// run that opens the valve (tube fill); the calibrations draw nothing through the group.
export function notStartedText(brewGuard, profile) {
  if (brewGuard?.hold === 'warm-up')
    return t`The machine refused the run: the boost warm-up holds runs until the boiler is down at its target.`;
  if (brewGuard?.hold === 'too-hot' && profile?.phases?.some(phase => phase.valve)) {
    const limit = brewGuard.limit;
    return t`The machine refused the run: the boiler is above ${limit} °C.`;
  }
  return t`The machine did not start the run.`;
}

export const otherProcessText = () =>
  t`A process started on the machine at the same moment, so this run did not start. That process was left running.`;

// For a run that ended with another process reported: the run sent neither its stop nor Standby.
export const leftToOtherText = () =>
  t`Another process was running on the machine, so this run left it running and did not put the machine in Standby.`;

// The profile to put back after a run: the selected one, unless it is one of these tools' own (a run that could not
// put the previous one back left it selected); then `earlier`, the one an earlier run would have put back, if any.
export function profileToRestore(selected, earlier = null) {
  if (selected && !isToolProfile(selected)) return selected;
  return earlier && !isToolProfile(earlier) ? earlier : null;
}

/**
 * Runs one calibration profile on the machine, for the Bluetooth-scale and kitchen-scale calibrations and Tube
 * fill: save and select the profile, brew mode, start, wait for the end; then Standby, put the previous profile back
 * and delete the calibration profile, so that the machine is not left on it. All of that needs this page: if it is closed
 * during the run, the module does the clean-up a minute after its end, and LeftOverProfileBanner offers it before that.
 *
 * It never takes over another process: it does not start while the module reports one active or while the socket is
 * down, and it checks again before it changes the mode and before it starts the process. The module starts whatever its
 * mode and selected profile say, so the start also needs Brew mode and this run's profile reported. A process the
 * module reports that is not this run's (by its phase name) ends the run's wait, and is then neither stopped nor put in
 * Standby.
 *
 * With the connection down, a requested stop and the clean-up wait for it, however long that takes. The module's first
 * report then decides what is still to do: only this run's own process is stopped, and a mode or profile that somebody
 * chose at the machine in the meantime stays.
 *
 * Options: `profile` to run; `prepare()`, awaited before anything on the machine changes, whose error refuses the run;
 * `record` to fetch the shot log; `log(message, tone)` for the user; `onStep(step)`, called as the run reaches 'save',
 * 'select', 'brew', 'snapshot' (recorded runs), 'start', 'download' (recorded runs), then in its clean-up 'standby' or
 * 'left-to-other' (brew mode was set: Standby is sent, or held back for another process), 'restore' and 'delete', again
 * for each time a lost connection makes the clean-up start over;
 * `keepShotAfterOther`, for a scale that weighs during the shot, so that water another process pumps later does not
 * change the weight; `fallbackProfileId`, see profileToRestore(); `fromSteam` to start in Steam mode too, which the run
 * then leaves by way of Standby.
 *
 * Returns { stop, done }. stop() ends the run early. done resolves, after the clean-up, to { stopped, shot,
 * leftToOther }. leftToOther is set when another process was reported during the run or at its end: Standby was then
 * not sent, and the machine is still running that process. shot is the parsed shot log when `record` is set and the
 * run was not stopped, and, unless `keepShotAfterOther` is set, no other process followed this run's (that one may
 * have pumped water into the jug); else null. It rejects with an Error whose message is for the user: the run's own
 * error, else the clean-up's: a mode or profile changed at the machine while the connection was down, or the error that
 * cut the clean-up off for the last time.
 */
export function startCalibrationShot(
  apiService,
  {
    profile,
    record,
    log,
    prepare = async () => {},
    onStep = () => {},
    keepShotAfterOther = false,
    fallbackProfileId = null,
    fromSteam = false,
  },
) {
  const listeners = [];
  let disposeGapEffect = () => {};
  let stopRequested = false;
  let activated = false;
  let own = false; // the module reported this run's process active
  let lastOwnAt = null; // ... and when it last did
  let lastOwnElapsed = null; // ... with this elapsed time (ms)
  let ended = false; // ... and then no longer
  let gap = false; // the connection was lost since the module last reported whether a process is active
  let changedInGap = false; // ... and its first report after that showed another mode or profile than the run's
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
    disposeGapEffect();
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
    // With the connection down no report of the end can come: go on to the clean-up, which waits for the connection and
    // then sends the stop.
    if (!machine.value.connected) {
      wait?.resolve();
      return;
    }
    // After a reconnect, the process may be another one until the module's first report says whose it is.
    if (own && !ended && !gap) {
      // The socket can be closed already while the app still counts as connected.
      try {
        sendStop();
      } catch {
        wait?.resolve();
        return;
      }
    }
    setTimeout(() => wait?.resolve(), STOP_GRACE_MS);
  };

  // The module reports a refusal inside a normal answer. A refused save or select leaves another profile selected, which
  // a start would then brew.
  const requestAccepted = async (message, refusedText = reason => reason) => {
    const response = await apiService.request(message);
    if (response?.error) throw new Error(refusedText(response.error));
    return response;
  };
  const profileRefusedText = reason =>
    t`The machine did not take this run's profile (${reason}), so nothing was started. Wait a moment and try again.`;

  const waitForEnd = () =>
    new Promise((resolve, reject) => {
      let startSentAt = Date.now();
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
        // Only this run's own start is confirmed here, and only while it is pending.
        if (!endWait || own || other) return;
        if (stopRequested) {
          endWait.resolve();
          try {
            apiService.send({ tp: 'req:brew:confirm:cancel' });
          } catch {
            // The confirmation then stays on the machine's screen; the run has ended either way.
          }
          return;
        }
        const labels = activeWarnings(parseWarningStates(m.warn)).map(w => w.label);
        const warnings = labels.join(', ') || t`unknown`;
        log(t`Starting despite warnings: ${warnings}`, 'warn');
        startSentAt = Date.now();
        apiService.send({ tp: 'req:process:activate', ignoreWarnings: true });
      });
      listen('evt:brew:confirm:cancel', () =>
        endWait?.reject(new Error(t`Shot start was cancelled on the machine.`)),
      );
      disposeGapEffect = effect(() => {
        if (!machine.value.connected) gap = true;
      });
      listen('evt:status', m => {
        // State-only frames carry no process key; only telemetry frames say whether it's active.
        let seen = processInFrame(m, profile);
        if (seen === null) return;
        // Without a lost connection, a report that seems to start later is only a late one.
        if (
          seen === 'own' &&
          (ended || restarted(m.process) || (gap && startedAfterOwn(m.process)))
        )
          seen = 'other';
        if (gap) {
          const { mode, selectedProfileId } = machine.value.status;
          changedInGap ||= mode !== MODE_BREW || selectedProfileId !== profile.id;
          gap = false;
        }
        if (seen === 'own') {
          own = true;
          lastOwnAt = Date.now();
          lastOwnElapsed = m.process.e;
          if (stopRequested) sendStop();
          return;
        }
        if (seen === 'other') other = true;
        if (own) {
          // Only one process runs at a time: another one, or none, means this run's has ended.
          ended = true;
          endWait?.resolve();
        } else if (machine.value.status.brewHeld) {
          // Reported in Brew mode only, so a run from Standby cannot know before its start; and in the state frames,
          // which carry no process.
          endWait?.reject(new Error(t`The machine is warming up.`));
        } else if (other) {
          // The start was ignored because that process was already running.
          endWait?.reject(new Error(otherProcessText()));
        } else if (Date.now() - startSentAt > START_TIMEOUT_MS) {
          // Counted only on a report that nothing runs: with the connection lost the run may well have started.
          endWait?.reject(new Error(notStartedText(machine.value.status?.brewGuard, profile)));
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

  // Before each step that would end or take over a running process; the requests before it give the module's reports
  // time to arrive. Synchronous up to the send that follows, so nothing can slip in between here.
  const checkStillFree = () => {
    if (processActive(machine.value.status)) {
      other = true;
      throw new Error(otherProcessText());
    }
  };

  // Resolves once the module reports Brew mode and this run's profile; someone may change either at the machine.
  const waitForStartState = async () => {
    const deadline = Date.now() + START_STATE_TIMEOUT_MS;
    for (;;) {
      checkStillFree();
      const { mode, selectedProfileId } = machine.value.status;
      if (stopRequested || (mode === MODE_BREW && selectedProfileId === profile.id)) return;
      if (Date.now() >= deadline) break;
      await new Promise(r => setTimeout(r, START_STATE_POLL_MS));
    }
    // The module ignores the mode change while it is not ready.
    const block = startBlock(machine.value);
    if (block === START_BLOCK.DISCONNECTED || block === START_BLOCK.NOT_READY) {
      throw new Error(startBlockText(block));
    }
    throw new Error(t`The mode or profile was changed on the machine, so this run did not start.`);
  };

  // By way of Standby: from Steam straight to Brew the module runs the boiler fill, which would block this run. Standby
  // ends the steam process.
  const leaveSteam = async () => {
    apiService.send({ tp: 'req:change-mode', mode: MODE_STANDBY });
    const deadline = Date.now() + START_STATE_TIMEOUT_MS;
    for (;;) {
      const { status } = machine.value;
      if (status.mode !== MODE_STEAM && !processActive(status)) return;
      if (Date.now() >= deadline) break;
      await new Promise(r => setTimeout(r, START_STATE_POLL_MS));
    }
    throw new Error(startBlockText(startBlock(machine.value)));
  };

  // The steps up to the end of the process and, when recorded, its shot log. Refused at its start, it changes nothing.
  const runShot = async () => {
    if (machine.value.status.mode === MODE_STEAM) await leaveSteam();
    if (stopRequested) return { stopped: true, shot: null };
    onStep('save');
    await requestAccepted({ tp: 'req:profiles:save', profile }, profileRefusedText);
    onStep('select');
    await requestAccepted({ tp: 'req:profiles:select', id: profile.id }, profileRefusedText);
    if (stopRequested) return { stopped: true, shot: null };
    // The module ends a running process when the mode changes.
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
    await waitForStartState();
    if (stopRequested) return { stopped: true, shot: null };
    onStep('start');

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
    try {
      apiService.send({ tp: 'req:process:activate' });
    } catch (e) {
      endWait?.resolve(); // else its timeout rejects later, with nobody waiting
      throw e;
    }
    await end;
    if (stopRequested || !record || (other && !keepShotAfterOther)) {
      return { stopped: stopRequested, shot: null };
    }

    log(t`Shot finished. Waiting for it to be saved to history...`, 'ok');
    const shotId = await waitForSavedShot(preIds);
    if (stopRequested) return { stopped: true, shot: null };
    onStep('download');
    log(t`Downloading shot #${shotId}`);
    const shot = await fetchAndParseShot(shotId, msg => log(msg));
    return stopRequested ? { stopped: true, shot: null } : { stopped: false, shot };
  };

  // A run's elapsed time only grows. Unlike the clock, this holds for a report that arrives late.
  const restarted = process => lastOwnElapsed !== null && process.e < lastOwnElapsed;

  // The module's first report of its process: it sends one every 500 ms while connected, after the mode and the selected
  // profile. The app's status from before a lost connection says nothing about what runs now.
  const nextReport = () =>
    new Promise(resolve => {
      const id = apiService.on('evt:status', m => {
        if (processInFrame(m, profile) === null) return;
        apiService.off('evt:status', id);
        resolve();
      });
    });

  // The phase name alone does not tell this run from a later one of the same profile, started at the machine or from
  // another tab while the connection was down. One process runs at a time, so a process that started after this run was
  // last reported is not this run.
  const startedAfterOwn = process =>
    lastOwnAt !== null &&
    Number.isFinite(process.e) &&
    Date.now() - process.e > lastOwnAt + SAME_RUN_MARGIN_MS;

  // One try at the clean-up, which throws when the connection is lost. `resumed`: after a reconnect whose first report
  // the run has not seen yet, or which showed another mode or profile. The status is then a report from after the
  // reconnect, which also shows what somebody did at the machine meanwhile. Returns the error to end the run with, or
  // null.
  const tryCleanUp = async (previousProfileId, resumed) => {
    const { status } = machine.value;
    let seen = processInFrame(status, profile);
    // A failed wait (timeout, lost connection) may leave the pump running.
    let mayRun = activated && !ended;
    if (resumed) {
      if (
        seen === 'own' &&
        (!mayRun || restarted(status.process) || startedAfterOwn(status.process))
      )
        seen = 'other';
      mayRun = seen === 'own';
      // Known from here on, also to a later try and to the messages about what is still waiting.
      if (!mayRun) ended = true;
    }
    // Either would end another process: one reported at any time during the run, or the one reported now.
    leftToOther = other || seen === 'other';
    if (mayRun && !leftToOther) apiService.send({ tp: 'req:process:deactivate' });

    const profileKept = !resumed || status.selectedProfileId === profile.id;
    const modeKept = !resumed || mayRun || (status.mode === MODE_BREW && profileKept);
    let error = null;
    if (brewModeSet && leftToOther) {
      onStep('left-to-other');
    } else if (brewModeSet && modeKept) {
      // Standby after every run, whatever the mode was before: brew mode would heat the boiler to the restored
      // profile's temperature while the owner weighs the water.
      onStep('standby');
      apiService.send({ tp: 'req:change-mode', mode: MODE_STANDBY });
    } else if (brewModeSet && status.mode !== MODE_STANDBY) {
      error = new Error(
        t`The mode or profile was changed on the machine while the connection was down, so this run did not put it in Standby.`,
      );
    }
    if (profileKept) {
      onStep('restore');
      await restoreProfile(apiService, previousProfileId, log);
    } else {
      rememberPreviousProfile(null);
    }
    onStep('delete');
    await deleteProfile(apiService, profile.id, log);
    return error;
  };

  // Returns the error to end the run with, or null.
  const cleanUp = async previousProfileId => {
    detach();
    for (let tries = 1; ; tries++) {
      const needsReport = tries > 1 || gap || !machine.value.connected;
      if (needsReport) {
        // A try can also end on a request without an answer, with the connection up: nothing waits for it then.
        if (!machine.value.connected) {
          log(
            activated && !ended
              ? t`The stop is waiting for the connection. To stop the run now, stop it at the machine.`
              : t`Restoring the previous profile is waiting for the connection.`,
            'warn',
          );
        }
        await nextReport();
      }
      try {
        return await tryCleanUp(previousProfileId, needsReport || changedInGap);
      } catch (e) {
        if (tries < CLEAN_UP_TRIES) continue;
        const reason = e.message;
        if (activated && !ended) log(t`Could not stop the run: ${reason}`, 'warn');
        else restoreFailed(reason, log);
        return e;
      }
    }
  };

  const run = async () => {
    // Refused before anything on the machine changes; nothing to put back.
    const checkStart = () => {
      const block = startBlock(machine.value, { fromSteam });
      if (block) throw new Error(startBlockText(block));
    };
    checkStart();
    await prepare();
    if (stopRequested) return { stopped: true, shot: null };
    checkStart();
    const previousProfileId = profileToRestore(
      machine.value.status.selectedProfileId,
      fallbackProfileId,
    );
    if (previousProfileId) rememberPreviousProfile(previousProfileId);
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
  };

  toolRuns.value++;
  const done = run()
    // Read after run()'s clean-up has decided on Standby.
    .then(result => ({ ...result, leftToOther }))
    .finally(() => toolRuns.value--);
  return { stop, done };
}
