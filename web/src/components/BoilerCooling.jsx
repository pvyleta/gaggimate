import { computed } from '@preact/signals';
import { useContext, useEffect, useRef, useState } from 'preact/hooks';
import { Trans, useLingui } from '@lingui/react/macro';
import { ApiServiceContext, machine } from '../services/ApiService.js';
import {
  COOLED_READINGS,
  COOLING_MAX_S,
  COOLING_PRESSURE_BAR,
  DEFAULT_COOLING_TARGET_C,
  MAX_COOLING_TARGET_C,
  MIN_COOLING_TARGET_C,
  coolingProfile,
  countCooledReadings,
  parseCoolingTarget,
} from '../utils/boilerCooling.js';
import { startCalibrationShot } from './PumpFlowCalibration/manual/runShot.js';
import LogPanel from './PumpFlowCalibration/LogPanel.jsx';

const live = computed(() => {
  const s = machine.value.status;
  return {
    connected: machine.value.connected,
    temperature: s.currentTemperature,
    pressure: s.currentPressure,
  };
});

const MAX_MINUTES = COOLING_MAX_S / 60;

// Flushes cold water through the boiler and out of the steam wand until the boiler reads the target (#304), so that a
// hot machine can be brought down quickly, for example before a PID autotune that needs it below 50 °C.
export default function BoilerCooling() {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);
  const bar = COOLING_PRESSURE_BAR;
  const minutes = MAX_MINUTES;
  const [targetText, setTargetText] = useState(String(DEFAULT_COOLING_TARGET_C));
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

  const target = parseCoolingTarget(targetText);
  const { connected, temperature, pressure } = live.value;
  const alreadyCool = Number.isFinite(target) && temperature > 0 && temperature <= target;

  const start = async () => {
    if (runRef.current || !Number.isFinite(target)) return;
    setLogs([]);
    setRunning(true);
    pushLog(t`Flushing at ${bar} bar until the boiler reads ${target} °C...`);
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
      const { stopped } = await run.done;
      if (reached) pushLog(t`The boiler is at ${target} °C or below.`, 'ok');
      else if (stopped) pushLog(t`Stopped.`, 'warn');
      else pushLog(t`Stopped after ${minutes} minutes; press Start to go on.`, 'warn');
      pushLog(t`The machine is in Standby.`, 'ok');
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
          Pushes cold water from the tank through the boiler and out of the steam wand at {bar} bar,
          heater off, until the boiler reads the target temperature; then the machine goes to
          Standby. Useful before a PID autotune, which needs the boiler below 50 °C.
        </Trans>
      </p>
      <div role='alert' className='alert alert-warning text-sm'>
        <span>
          <Trans>
            Fill the water tank, put a jug of at least 1 litre under the steam wand and open the
            steam valve. The first spurts are steam and very hot water. The sensor lags the water a
            little, so the boiler can warm up a few degrees after the stop. A run stops after at
            most {minutes} minutes.
          </Trans>
        </span>
      </div>
      <div className='bg-base-200 grid grid-cols-2 gap-3 rounded-md p-3 text-sm'>
        <div>
          <div className='text-base-content/60 text-xs'>
            <Trans>Boiler</Trans>
          </div>
          <div className='font-mono text-lg font-semibold'>
            {connected && Number.isFinite(temperature) ? `${temperature.toFixed(1)} °C` : '—'}
          </div>
        </div>
        <div>
          <div className='text-base-content/60 text-xs'>
            <Trans>Pressure</Trans>
          </div>
          <div className='font-mono text-lg font-semibold'>
            {connected && running && Number.isFinite(pressure) ? `${pressure.toFixed(1)} bar` : '—'}
          </div>
        </div>
      </div>
      <div className='flex flex-wrap items-end justify-end gap-3'>
        <label className='form-control'>
          <span className='label-text text-sm'>
            <Trans>Stop at (°C)</Trans>
          </span>
          <input
            type='number'
            inputMode='decimal'
            min={MIN_COOLING_TARGET_C}
            max={MAX_COOLING_TARGET_C}
            className={`input input-bordered input-sm w-24 ${Number.isFinite(target) ? '' : 'input-error'}`}
            value={targetText}
            disabled={running}
            onInput={e => setTargetText(e.target.value)}
          />
        </label>
        {running ? (
          <button
            type='button'
            className='btn btn-error btn-sm'
            onClick={() => runRef.current?.stop()}
          >
            <Trans>Stop</Trans>
          </button>
        ) : (
          <button
            type='button'
            className='btn btn-primary btn-sm'
            disabled={!connected || !Number.isFinite(target) || alreadyCool}
            onClick={start}
          >
            <Trans>Start cooling</Trans>
          </button>
        )}
      </div>
      {alreadyCool && !running && (
        <p className='text-base-content/60 text-right text-xs'>
          <Trans>The boiler is already at or below the target.</Trans>
        </p>
      )}
      {logs.length > 0 && <LogPanel logs={logs} />}
    </div>
  );
}
