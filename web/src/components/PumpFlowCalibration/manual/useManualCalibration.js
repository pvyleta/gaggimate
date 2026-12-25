import { useCallback, useContext, useEffect, useRef, useState } from 'preact/hooks';
import { ApiServiceContext, updateSettingsCache } from '../../../services/ApiService.js';
import {
  CALIBRATION_PRESSURES,
  CalibrationError,
  LONG_HOLD_S,
  MIN_FLOW,
  SHORT_HOLD_S,
  computeFactor,
  measureRun,
  measuredCoefficients,
  parseCoefficients,
  parseGrams,
  runProfile,
  setupProfile,
  setupWatch,
  summaryCoefficients,
  weightNote,
  withRunEntry,
} from '../../../utils/manualPumpCalibration.js';
import { processInFrame } from '../../../utils/machineProcess.js';
import { fetchCoefficients, postCoefficients } from '../api.js';
import { leftToOtherText, startCalibrationShot } from './runShot.js';
import { t } from '@lingui/core/macro';

export const STEP = Object.freeze({
  INTRO: 'intro',
  SETUP: 'setup',
  SHORT: 'short',
  LONG: 'long',
  RESULT: 'result',
  SUMMARY: 'summary',
});

export const HOLD_SECONDS = { [STEP.SHORT]: SHORT_HOLD_S, [STEP.LONG]: LONG_HOLD_S };

const NEXT_STEP = { [STEP.SHORT]: STEP.LONG, [STEP.LONG]: STEP.RESULT };

// Used by both calibrations.
export function errorText(err) {
  if (!(err instanceof CalibrationError)) return err?.message || String(err);
  const p = err.params;
  const pressure = p.pressure;
  switch (err.code) {
    case 'no-hold':
      return t`The shot log has no Measure phase at ${pressure} bar. Did the run end before the pressure was reached?`;
    case 'hold-short': {
      const holdTime = p.holdTime.toFixed(1);
      const holdSeconds = p.holdSeconds;
      return t`The Measure phase lasted ${holdTime} s of ${holdSeconds} s. Was the run stopped early?`;
    }
    case 'pressure-off': {
      const holdPressure = p.holdPressure.toFixed(2);
      return t`The Measure phase averaged ${holdPressure} bar instead of ${pressure} bar. Repeat the set-up and turn the steam valve until the gauge holds ${pressure} bar.`;
    }
    case 'flow-low': {
      const holdFlow = p.holdFlow.toFixed(1);
      return t`The flow averaged ${holdFlow} ml/s, below ${MIN_FLOW} ml/s. Repeat the set-up and open the steam valve a little.`;
    }
    case 'no-flow':
      return t`The shot log shows no pump flow.`;
    case 'grams-not-more':
      return t`The ${LONG_HOLD_S} s run must weigh more than the ${SHORT_HOLD_S} s run. Check the weights you entered.`;
    case 'pumped-not-more':
      return t`The ${LONG_HOLD_S} s run did not pump more water than the ${SHORT_HOLD_S} s run. Repeat both runs.`;
    case 'factor-range': {
      const factor = p.factor.toFixed(3);
      return t`The factor at ${pressure} bar is ${factor}, outside the plausible range of 0.5 to 2. Check the weights, and that the steam valve was not moved between the runs.`;
    }
    case 'coeffs-changed':
      return t`The pump model on the machine changed between the two runs at ${pressure} bar. Repeat both runs.`;
    case 'coeffs-poly': {
      const raw = p.raw;
      return t`The current coefficients "${raw}" are a polynomial model. This tool only adjusts the two-value form: flow at 1 bar, flow at 9 bar.`;
    }
    case 'coeffs-invalid': {
      const raw = p.raw;
      return t`Current coefficients are not numeric: "${raw}"`;
    }
    default:
      return err.message;
  }
}

/**
 * useManualCalibration
 * The kitchen-scale calibration (#299) as a wizard: for each pressure chosen, a set-up run (the owner turns the steam
 * valve until the pressure and enough flow hold; it then goes on by itself), a short and a long run, each weighed by hand, then the factor. The summary shows the
 * old and new coefficients and saves them.
 */
export function useManualCalibration({ onApplied }) {
  const apiService = useContext(ApiServiceContext);

  const [pressures, setPressures] = useState([]);
  const [index, setIndex] = useState(0);
  const [step, setStep] = useState(STEP.INTRO);
  const [running, setRunning] = useState(false);
  const [advice, setAdvice] = useState('wait'); // from setupWatch, during a set-up run
  const [runs, setRuns] = useState({}); // { [pressure]: { short, long } } from measureRun, with the run's pump model
  const [grams, setGramsState] = useState({}); // { [pressure]: { short, long } } as typed
  const [results, setResults] = useState({}); // { [pressure]: computeFactor's result, with the runs' pump model }
  const [error, setError] = useState(null);
  const [logs, setLogs] = useState([]);
  const [saving, setSaving] = useState(false);
  const [saved, setSaved] = useState(null); // { from, to } once saved

  const runRef = useRef(null);
  // Bumped by begin and reset: a run started before then still ends on the machine, but its outcome and progress lines are
  // no longer this wizard's.
  const wizardRef = useRef(0);
  const mountedRef = useRef(true);

  // Leaving the page stops a run; runShot still puts the previous profile back.
  useEffect(
    () => () => {
      mountedRef.current = false;
      runRef.current?.stop();
    },
    [],
  );

  const pressure = pressures[index];

  const pushLog = useCallback((msg, tone = 'info') => {
    if (!mountedRef.current) return;
    setLogs(prev => [...prev, { key: prev.length, msg, tone }]);
  }, []);

  const begin = useCallback(() => {
    wizardRef.current++;
    setPressures(CALIBRATION_PRESSURES);
    setIndex(0);
    setRuns({});
    setGramsState({});
    setResults({});
    setError(null);
    setLogs([]);
    setSaved(null);
    setStep(STEP.SETUP);
  }, []);

  const reset = useCallback(() => {
    wizardRef.current++;
    runRef.current?.stop();
    setPressures([]);
    setIndex(0);
    setError(null);
    setLogs([]);
    setSaved(null);
    setStep(STEP.INTRO);
  }, []);

  const run = useCallback(
    async kind => {
      if (runRef.current || !apiService || pressure === undefined) return;
      const p = pressure;
      const record = kind !== STEP.SETUP;
      const profile = record ? runProfile(p, HOLD_SECONDS[kind]) : setupProfile(p);
      setError(null);
      setRunning(true);
      if (record) {
        // The weight typed for an earlier run of this kind belongs to that run, not to the one starting.
        setRuns(prev => withRunEntry(prev, p, kind, null));
        setGramsState(prev => withRunEntry(prev, p, kind, ''));
        const holdSeconds = HOLD_SECONDS[kind];
        pushLog(t`${p} bar: starting the ${holdSeconds} s run...`);
      } else {
        // It moves the valve, and both measuring runs need the same one.
        setRuns(prev => ({ ...prev, [p]: {} }));
        setGramsState(prev => ({ ...prev, [p]: {} }));
        pushLog(t`${p} bar: starting the set-up run...`);
      }
      const wizard = wizardRef.current;
      const current = () => mountedRef.current && wizardRef.current === wizard;
      // Warnings still show from a stale run: a failed profile restore is the only sign that the machine was left on a
      // calibration profile.
      const log = (msg, tone) => {
        if (current() || (mountedRef.current && (tone === 'warn' || tone === 'err')))
          pushLog(msg, tone);
      };
      let coeffs = null;
      const handle = startCalibrationShot(apiService, {
        profile,
        record,
        log,
        prepare: async () => {
          coeffs = await fetchCoefficients();
          parseCoefficients(coeffs);
        },
      });
      runRef.current = handle;
      let steady = false;
      let statusId = null;
      if (!record) {
        setAdvice('wait');
        const watch = setupWatch(p);
        statusId = apiService.on('evt:status', m => {
          if (steady || processInFrame(m, profile) !== 'own') return;
          const seen = watch.add({ t: Date.now(), cp: m.pr, fl: m.fl });
          if (current()) setAdvice(seen.advice);
          if (!seen.steady) return;
          steady = true;
          handle.stop();
        });
      }
      try {
        const { stopped, shot, leftToOther } = await handle.done;
        if (leftToOther) log(leftToOtherText(), 'warn');
        if (!current()) return;
        if (!record) {
          // The valve position is what the set-up leaves behind, and another process does not move it.
          if (steady) {
            pushLog(t`Set-up done.`, 'ok');
            setStep(STEP.SHORT);
          } else if (stopped) {
            pushLog(t`Set-up stopped before the pressure and flow held steady. Repeat it.`, 'warn');
          } else {
            pushLog(t`The pressure and flow did not hold steady. Repeat the set-up.`, 'warn');
          }
        } else if (leftToOther) {
          // That process may have pumped water into the jug: the weight would not be this run's.
          pushLog(
            t`Run not recorded: water from the other process may be in the cup. Repeat the run when that process has ended.`,
            'warn',
          );
        } else if (stopped) {
          pushLog(t`Run stopped; repeat it to get a weight.`, 'warn');
        } else {
          const measured = {
            ...measureRun(shot.samples, p, HOLD_SECONDS[kind]),
            coeffs,
            shotId: shot.id,
          };
          setRuns(prev => withRunEntry(prev, p, kind, measured));
          pushLog(t`Run recorded.`, 'ok');
        }
      } catch (err) {
        if (!current()) return;
        const message = errorText(err);
        setError(message);
        pushLog(t`Error: ${message}`, 'err');
      } finally {
        if (statusId !== null) apiService.off('evt:status', statusId);
        runRef.current = null;
        if (mountedRef.current) setRunning(false);
      }
    },
    [apiService, pressure, pushLog],
  );

  const start = useCallback(() => run(step), [run, step]);

  const repeatSetup = useCallback(() => {
    setStep(STEP.SETUP);
    return run(STEP.SETUP);
  }, [run]);

  const stop = useCallback(() => runRef.current?.stop(), []);

  const setGrams = useCallback(
    (kind, text) => {
      setGramsState(prev => withRunEntry(prev, pressure, kind, text));
    },
    [pressure],
  );

  // Kept in the run's shot notes on the machine. A failure costs only the record, so the calibration goes on.
  const storeWeight = useCallback(
    async (p, kind, measured, weight) => {
      const id = measured.shotId;
      try {
        const { notes } = await apiService.request({ tp: 'req:history:notes:get', id });
        const text = weightNote(p, HOLD_SECONDS[kind], weight, measured);
        const response = await apiService.request({
          tp: 'req:history:notes:save',
          id,
          notes: { rating: 0, ...notes, id, notes: text },
        });
        if (response?.error) throw new Error(response.error);
      } catch (err) {
        const message = err.message;
        pushLog(t`Could not store the weight with the shot: ${message}`, 'warn');
      }
    },
    [apiService, pushLog],
  );

  const goTo = useCallback(target => {
    setError(null);
    setStep(target);
  }, []);

  const next = useCallback(() => {
    setError(null);
    const measured = runs[pressure]?.[step];
    if (measured) storeWeight(pressure, step, measured, parseGrams(grams[pressure]?.[step]));
    if (step === STEP.LONG) {
      const g = grams[pressure] || {};
      const r = runs[pressure] || {};
      try {
        const result = computeFactor(
          pressure,
          { ...r.short, grams: parseGrams(g.short) },
          { ...r.long, grams: parseGrams(g.long) },
        );
        setResults(prev => ({ ...prev, [pressure]: { ...result, coeffs: r.long.coeffs } }));
      } catch (err) {
        setResults(prev => ({ ...prev, [pressure]: null }));
        setError(errorText(err));
      }
      setStep(STEP.RESULT);
    } else if (step === STEP.RESULT) {
      if (index + 1 < pressures.length) {
        setIndex(index + 1);
        setStep(STEP.SETUP);
      } else {
        setStep(STEP.SUMMARY);
      }
    } else if (NEXT_STEP[step]) {
      setStep(NEXT_STEP[step]);
    }
  }, [grams, index, pressure, pressures.length, runs, step, storeWeight]);

  const factors = Object.fromEntries(
    Object.entries(results)
      .filter(([, r]) => r)
      .map(([p, r]) => [p, r.factor]),
  );
  const { from: fromCoeffs, to: newCoeffs } = summaryCoefficients(
    measuredCoefficients(results),
    factors,
    saved,
  );

  const apply = useCallback(async () => {
    if (!newCoeffs || saved) return;
    setSaving(true);
    try {
      updateSettingsCache(await postCoefficients(newCoeffs));
      pushLog(t`Coefficients saved to machine: ${newCoeffs}`, 'ok');
      setSaved({ from: fromCoeffs, to: newCoeffs });
      onApplied?.(newCoeffs);
    } catch (err) {
      const message = err.message;
      pushLog(t`Save failed: ${message}`, 'err');
    } finally {
      setSaving(false);
    }
  }, [fromCoeffs, newCoeffs, onApplied, pushLog, saved]);

  return {
    step,
    pressure,
    pressures,
    index,
    running,
    advice,
    run: runs[pressure] || {},
    grams: grams[pressure] || {},
    result: results[pressure],
    results,
    fromCoeffs,
    newCoeffs,
    error,
    logs,
    saving,
    saved: !!saved,
    begin,
    reset,
    start,
    repeatSetup,
    stop,
    setGrams,
    goTo,
    next,
    apply,
  };
}
