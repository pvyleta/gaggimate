import { computed } from '@preact/signals';
import { useContext, useEffect, useState } from 'preact/hooks';
import { Trans, useLingui } from '@lingui/react/macro';
import { ApiServiceContext, machine } from '../services/ApiService.js';
import { COLD_C } from '../utils/brewGuard.js';
import { startBlock } from '../utils/machineProcess.js';
import { toolRuns } from '../utils/toolProfile.js';
import { startBlockText } from './PumpFlowCalibration/manual/runShot.js';
import { coolingResultText } from './coolingResultText.js';

// A start shows in the machine's reports within a second; it refuses one without an answer.
const START_SHOWS_MS = 5000;

const live = computed(() => {
  const { connected, status } = machine.value;
  const guard = status.brewGuard;
  const toCold = guard?.coolingGoal === COLD_C;
  return {
    connected,
    temperature: status.currentTemperature,
    tankLow: status.tankLevelOK === false,
    running: toCold && guard.cooling === 'running',
    result: toCold ? guard.result : 'none',
    blocked: startBlock(machine.value),
  };
});

// Cold water through the boiler and out of the steam wand until it reads COLD_C (#304), for example before a PID autotune,
// which needs it below 50 °C. The machine runs it and ends it in Standby, with or without this page (#689): the card
// starts it, shows it and stops it.
export default function BoilerCooling() {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);
  const { connected, temperature, tankLow, running, result, blocked } = live.value;
  const [start, setStart] = useState('none'); // 'sent' until the run shows, 'ignored' when it did not

  useEffect(() => {
    // A run can also end before the page has seen it run.
    if (running || result !== 'none') setStart('none');
  }, [running, result]);
  useEffect(() => {
    if (start !== 'sent') return undefined;
    const timer = setTimeout(
      () => setStart(now => (now === 'sent' ? 'ignored' : now)),
      START_SHOWS_MS,
    );
    return () => clearTimeout(timer);
  }, [start]);

  // The socket can be closed already while the app still counts as connected.
  const send = message => {
    try {
      apiService.send(message);
      return true;
    } catch {
      return false;
    }
  };
  const startCooling = () => {
    setStart(send({ tp: 'req:cool:cold' }) ? 'sent' : 'ignored');
  };
  const stop = () => send({ tp: 'req:process:deactivate' }); // not sent: the button stays

  const starting = start === 'sent';
  const alreadyCool = temperature > 0 && temperature <= COLD_C;
  let blockText = startBlockText(blocked);
  if (!blockText && tankLow) blockText = t`Fill the tank to cool the boiler.`;
  let note = null;
  if (!starting && !running) {
    note = start === 'ignored' ? t`The machine did not start the run.` : coolingResultText(result);
  }

  return (
    <div className='space-y-3 p-4'>
      <p className='text-base-content/70 text-sm'>
        <Trans>Run cold water through the steam wand to cool the boiler below 50 °C.</Trans>{' '}
        <Trans>Open the wand slowly.</Trans>
      </p>
      <div className='flex items-center justify-between gap-3'>
        <div className='font-mono text-2xl font-semibold'>
          {connected && Number.isFinite(temperature) ? `${temperature.toFixed(1)} °C` : '—'}
        </div>
        {running ? (
          <button type='button' className='btn btn-error' disabled={!connected} onClick={stop}>
            <Trans>Stop</Trans>
          </button>
        ) : (
          <button
            type='button'
            className='btn btn-primary'
            disabled={starting || toolRuns.value > 0 || !!blockText || alreadyCool}
            title={blockText ?? undefined}
            onClick={startCooling}
          >
            <Trans>Start cooling</Trans>
          </button>
        )}
      </div>
      {!running && !starting && blockText && <p className='text-warning text-sm'>{blockText}</p>}
      {note && (
        <p className='text-sm font-medium' role='status'>
          {note}
        </p>
      )}
    </div>
  );
}
