import { computed } from '@preact/signals';
import { useContext, useEffect, useRef, useState } from 'preact/hooks';
import { Trans, useLingui } from '@lingui/react/macro';
import { ApiServiceContext, machine } from '../services/ApiService.js';
import {
  COOLED_READINGS,
  COOLING_MAX_S,
  COOLING_TARGET_C,
  coolingProfile,
  countCooledReadings,
} from '../utils/boilerCooling.js';
import {
  calibrationBlock,
  leftToOtherText,
  startBlockText,
  startCalibrationShot,
} from '../utils/calibrationRun.js';
import LogPanel from './LogPanel.jsx';

const live = computed(() => ({
  connected: machine.value.connected,
  temperature: machine.value.status.currentTemperature,
  blocked: calibrationBlock(),
}));

// Flushes cold water through the boiler and out of the steam wand until the boiler reads the target, so that a hot
// machine can be brought down quickly, for example before a PID autotune that needs it below 50 °C.
export default function BoilerCooling() {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);
  const target = COOLING_TARGET_C;
  const minutes = COOLING_MAX_S / 60;
  const [running, setRunning] = useState(false);
  const [logs, setLogs] = useState([]);
  const runRef = useRef(null);
  const mounted = useRef(true);

  useEffect(
    () => () => {
      mounted.current = false;
      runRef.current?.stop();
    },
    [],
  );

  const pushLog = (msg, tone) => {
    if (!mounted.current) return;
    setLogs(prev => [...prev, { key: prev.length, msg, tone }]);
  };

  const { connected, temperature, blocked } = live.value;
  const alreadyCool = temperature > 0 && temperature <= target;

  const start = async () => {
    if (runRef.current) return;
    setLogs([]);
    setRunning(true);
    const run = startCalibrationShot(apiService, {
      profile: coolingProfile(),
      record: false,
      log: pushLog,
    });
    runRef.current = run;
    let cooled = 0;
    let reached = false;
    const statusId = apiService.on('evt:status', m => {
      if (!Object.prototype.hasOwnProperty.call(m, 'ct')) return;
      cooled = countCooledReadings(cooled, Number(m.ct), target);
      if (cooled >= COOLED_READINGS && !reached) {
        reached = true;
        run.stop();
      }
    });
    try {
      const { stopped, leftToOther } = await run.done;
      if (leftToOther) {
        // Not in Standby, and the run may have ended early for that process.
        if (reached) pushLog(t`Cooled to ${target} °C.`, 'ok');
        pushLog(leftToOtherText(), 'warn');
      } else if (reached) pushLog(t`Cooled to ${target} °C. The machine is in Standby.`, 'ok');
      else if (stopped) pushLog(t`Stopped. The machine is in Standby.`, 'warn');
      else
        pushLog(t`Not cool yet after ${minutes} minutes; refill the tank and start again.`, 'warn');
    } catch (e) {
      const message = e.message;
      pushLog(message, 'err');
    } finally {
      apiService.off('evt:status', statusId);
      runRef.current = null;
      if (mounted.current) setRunning(false);
    }
  };

  return (
    <div className='space-y-3 p-4'>
      <p className='text-base-content/70 text-sm'>
        <Trans>
          Run cold water through the boiler and out of the steam wand to cool it below 50 °C. Only
          for machines whose steam wand draws its water from the boiler.
        </Trans>
      </p>
      <div role='alert' className='alert alert-warning text-sm'>
        <span>
          <Trans>
            Fill the tank, open the steam valve and put a jug of at least 1.5 litres under the steam
            wand; the first spurts are hot. Cold water then flows through the boiler, heater off,
            until it reads {target} °C. Keep this page open: it stops the run.
          </Trans>
        </span>
      </div>
      <div className='flex items-center justify-between gap-3'>
        <div className='font-mono text-2xl font-semibold'>
          {connected && Number.isFinite(temperature) ? `${temperature.toFixed(1)} °C` : '—'}
        </div>
        {running ? (
          <button type='button' className='btn btn-error' onClick={() => runRef.current?.stop()}>
            <Trans>Stop</Trans>
          </button>
        ) : (
          <button
            type='button'
            className='btn btn-primary'
            disabled={!!blocked || alreadyCool}
            title={startBlockText(blocked) ?? undefined}
            onClick={start}
          >
            <Trans>Start cooling</Trans>
          </button>
        )}
      </div>
      {!running && blocked && <p className='text-warning text-sm'>{startBlockText(blocked)}</p>}
      {logs.length > 0 && <LogPanel logs={logs} />}
    </div>
  );
}
