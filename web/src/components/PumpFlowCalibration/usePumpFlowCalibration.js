import { useCallback, useContext, useEffect, useRef, useState } from 'preact/hooks';
import { ApiServiceContext, machine, updateSettingsCache } from '../../services/ApiService.js';
import { analyze, parseCoeffs } from '../../utils/pumpFlowCalibration.js';
import { postCoefficients } from './api.js';
import {
  calibrationBlock,
  leftToOtherText,
  profileToRestore,
  startBlockText,
  startCalibrationShot,
} from './calibrationShot.js';
import { PHASE } from './constants.js';
import { CALIBRATION_PROFILE } from './profile.js';
import { t } from '@lingui/core/macro';

// The log line for each step of the run; 'download' and 'left-to-other' are handled apart.
function stepLog(step) {
  switch (step) {
    case 'save':
      return [t`Saving calibration profile...`];
    case 'select':
      return [t`Selecting calibration profile...`];
    case 'brew':
      return [t`Switching to BREW mode...`];
    case 'snapshot':
      return [t`Snapshotting shot history...`];
    case 'start':
      return [t`Starting shot — adjust the steam valve to reach 1 bar, then 9 bar.`, 'ok'];
    case 'standby':
      return [t`Switching to Standby...`];
    case 'restore':
      return [t`Restoring previous profile...`];
    case 'delete':
      return [t`Removing calibration profile...`];
    default:
      return null;
  }
}

/**
 * usePumpFlowCalibration
 * Drives the pump-flow calibration flow against a connected GaggiMate over
 * the existing ApiService WebSocket; the run itself is startCalibrationShot().
 * Owns the full state machine (idle → running → analyzing → done | error)
 * plus the eventual save back to /api/settings; the consuming component only
 * needs to render.
 *
 * @param {object} opts
 * @param {string} opts.currentCoeffs - Current `pumpModelCoeffs` value, format "X,Y".
 * @param {(newCoeffs: string) => void} [opts.onApplied] - Called after a successful save.
 *
 * Returns:
 * - phase: PHASE — current state (use the exported PHASE enum to compare)
 * - logs: Array<{ key, msg, tone }> — append-only progress log
 * - results: { oneBar, nineBar, newCoeffs } | null — populated when phase is DONE
 * - saving: boolean — true while POST /api/settings is in flight
 * - saved: boolean — true after a successful save
 * - busy: boolean — convenience: phase === RUNNING || ANALYZING
 * - start: () => Promise<void> — kick off a calibration run
 * - apply: () => Promise<void> — write `results.newCoeffs` to the machine
 * - reset: () => void — return to IDLE and clear logs/results
 */
export function usePumpFlowCalibration({ currentCoeffs, onApplied }) {
  const apiService = useContext(ApiServiceContext);

  const [phase, setPhase] = useState(PHASE.IDLE);
  const [logs, setLogs] = useState([]);
  const [results, setResults] = useState(null);
  const [saving, setSaving] = useState(false);
  const [saved, setSaved] = useState(false);

  // The run in progress ({ stop, done } of startCalibrationShot()), or null.
  const runRef = useRef(null);
  // Survives Retry, where the selected profile is already the calibration profile.
  const restoreProfileRef = useRef(null);
  // Prevents start() from running concurrently with itself, including during
  // the run's clean-up (profile restore and delete), which would interleave
  // the two runs' profile requests.
  const inFlightRef = useRef(false);

  // Leaving the page mid-run stops the run; its clean-up still puts the previous profile back.
  useEffect(() => () => runRef.current?.stop(), []);

  const pushLog = useCallback((msg, tone = 'info') => {
    setLogs(prev => [...prev, { key: prev.length, msg, tone }]);
  }, []);

  const reset = useCallback(() => {
    runRef.current?.stop();
    setPhase(PHASE.IDLE);
    setLogs([]);
    setResults(null);
    setSaving(false);
    setSaved(false);
  }, []);

  const onStep = useCallback(
    step => {
      if (step === 'download') {
        setPhase(PHASE.ANALYZING);
      } else if (step === 'left-to-other') {
        // The analysis stands: it reads only this run's Measure phases.
        pushLog(leftToOtherText(), 'warn');
      } else {
        const line = stepLog(step);
        if (line) pushLog(...line);
      }
    },
    [pushLog],
  );

  const start = useCallback(async () => {
    if (inFlightRef.current) return;
    if (!apiService) {
      pushLog(t`Internal error: ApiService unavailable.`, 'err');
      setPhase(PHASE.ERROR);
      return;
    }
    // startCalibrationShot() refuses this too; checking here keeps the reason as the log's only line.
    const block = calibrationBlock();
    if (block) {
      setLogs([{ key: 0, msg: startBlockText(block), tone: 'err' }]);
      setResults(null);
      setPhase(PHASE.ERROR);
      return;
    }
    inFlightRef.current = true;
    setLogs([]);
    setResults(null);
    setSaved(false);
    setPhase(PHASE.RUNNING);

    try {
      // Validate the existing coefficients first so a malformed value can't
      // waste a full calibration shot (water + scale + portafilter).
      const [c1, c9] = parseCoeffs(currentCoeffs);

      restoreProfileRef.current = profileToRestore(
        machine.value.status.selectedProfileId,
        restoreProfileRef.current,
      );
      const run = startCalibrationShot(apiService, {
        profile: CALIBRATION_PROFILE,
        record: true,
        log: pushLog,
        onStep,
        // The scale's weight is in the shot itself, so a process after this run's does not change it.
        keepShotAfterOther: true,
        fallbackProfileId: restoreProfileRef.current,
      });
      runRef.current = run;
      const { stopped, shot } = await run.done;
      if (stopped) throw new Error(t`Calibration cancelled.`);

      const sampleCount = shot.samples.length;
      const version = shot.version;
      pushLog(t`Parsed ${sampleCount} samples (v${version}).`);

      const oneBar = analyze(shot.samples, 1);
      const nineBar = analyze(shot.samples, 9);
      const newCoeffs = `${(c1 * oneBar.factor).toFixed(3)},${(c9 * nineBar.factor).toFixed(3)}`;
      setResults({ oneBar, nineBar, newCoeffs });

      pushLog(t`Analysis complete.`, 'ok');
      setPhase(PHASE.DONE);
    } catch (err) {
      const message = err.message;
      pushLog(t`Error: ${message}`, 'err');
      setPhase(PHASE.ERROR);
    } finally {
      runRef.current = null;
      inFlightRef.current = false;
    }
  }, [apiService, currentCoeffs, onStep, pushLog]);

  const apply = useCallback(async () => {
    if (!results) return;
    setSaving(true);
    try {
      updateSettingsCache(await postCoefficients(results.newCoeffs));
      const newCoeffs = results.newCoeffs;
      pushLog(t`Coefficients saved to machine: ${newCoeffs}`, 'ok');
      setSaved(true);
      onApplied?.(results.newCoeffs);
    } catch (err) {
      const message = err.message;
      pushLog(t`Save failed: ${message}`, 'err');
    } finally {
      setSaving(false);
    }
  }, [results, pushLog, onApplied]);

  const busy = phase === PHASE.RUNNING || phase === PHASE.ANALYZING;

  return { phase, logs, results, saving, saved, busy, start, apply, reset };
}
