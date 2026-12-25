import { useContext, useEffect, useRef, useState } from 'preact/hooks';
import { ApiServiceContext } from '../services/ApiService.js';
import { leftToOtherText, startCalibrationShot } from './PumpFlowCalibration/manual/runShot.js';

// The state of a card that runs one pump tool's profile (Cool the boiler, Tube fill) with startCalibrationShot(): whether
// it runs, its log, start and stop. Leaving the page stops the run.
export function useToolRun() {
  const apiService = useContext(ApiServiceContext);
  const [running, setRunning] = useState(false);
  const [logs, setLogs] = useState([]);
  const runRef = useRef(null);
  const mounted = useRef(true);
  const logKey = useRef(0);

  useEffect(
    () => () => {
      mounted.current = false;
      runRef.current?.stop();
    },
    [],
  );

  const pushLog = (msg, tone) => {
    if (!mounted.current) return;
    logKey.current += 1;
    const key = logKey.current;
    setLogs(prev => [...prev, { key, msg, tone }]);
  };

  const stop = () => runRef.current?.stop();

  // onStatus(message) gets every status report during the run; onEnd(result, log) says how the run ended, result being
  // what startCalibrationShot() resolves to, with elapsedMs since the start was sent.
  const start = async (profile, { onStatus = () => {}, onEnd }) => {
    if (runRef.current) return;
    setLogs([]);
    setRunning(true);
    let startedAt = Date.now();
    let endedAt = null;
    const run = startCalibrationShot(apiService, {
      profile,
      record: false,
      log: pushLog,
      onStep: step => {
        if (step === 'start') startedAt = Date.now();
        // The clean-up's first step.
        else if (step === 'standby' || step === 'left-to-other') endedAt ??= Date.now();
      },
    });
    runRef.current = run;
    const statusId = apiService.on('evt:status', onStatus);
    try {
      const result = await run.done;
      onEnd({ ...result, elapsedMs: (endedAt ?? Date.now()) - startedAt }, pushLog);
      if (result.leftToOther) pushLog(leftToOtherText(), 'warn');
    } catch (e) {
      const message = e.message;
      pushLog(message, 'err');
    } finally {
      apiService.off('evt:status', statusId);
      runRef.current = null;
      if (mounted.current) setRunning(false);
    }
  };

  return { running, logs, start, stop };
}
