import { useContext, useEffect, useRef, useState } from 'preact/hooks';
import { ApiServiceContext } from '../services/ApiService.js';
import { processInFrame } from '../utils/machineProcess.js';
import { toolRuns } from '../utils/toolProfile.js';
import { leftToOtherText, startCalibrationShot } from './PumpFlowCalibration/manual/runShot.js';

// The state of a card that runs one pump tool's profile (Tube fill) with
// startCalibrationShot(): whether it runs, whether another tool of this page
// does (`busy`), its log, start and stop. Leaving the page stops the run.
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

  // onEnd(result, log) says how the run ended, result being
  // what startCalibrationShot() resolves to, with the time from the start to
  // the run's last report (seenMs) and to its end (elapsedMs, later than the
  // real end when the connection was down). fromSteam: see
  // startCalibrationShot().
  const start = async (profile, {fromSteam = false, onEnd}) => {
      // Two runs at once would mix up which profile to put back.
      if (runRef.current || toolRuns.value > 0)
          return;
      setLogs([]);
      setRunning(true);
      let startedAt = Date.now();
      let endedAt = null;
      let seenAt = null;
      const run = startCalibrationShot(apiService, {
          profile,
          record : false,
          fromSteam,
          log : pushLog,
          onStep : step => {
              if (step === 'start')
                  startedAt = Date.now();
              // The clean-up's first step.
              else if (step === 'standby' || step === 'left-to-other')
                  endedAt ??= Date.now();
          },
      });
      runRef.current = run;
      const statusId = apiService.on('evt:status', m => {
          if (processInFrame(m, profile) === 'own')
              seenAt = Date.now();
      });
      try {
          const result = await run.done;
          const elapsedMs = (endedAt ?? Date.now()) - startedAt;
          onEnd({
              ...result,
              elapsedMs,
              seenMs : (seenAt ?? startedAt) - startedAt
          },
                pushLog);
          if (result.leftToOther)
              pushLog(leftToOtherText(), 'warn');
      } catch (e) {
          const message = e.message;
          pushLog(message, 'err');
      } finally {
          apiService.off('evt:status', statusId);
          runRef.current = null;
          if (mounted.current)
              setRunning(false);
      }
  };

  return { running, busy: !running && toolRuns.value > 0, logs, start, stop };
}
