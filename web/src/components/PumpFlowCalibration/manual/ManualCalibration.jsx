import { computed } from '@preact/signals';
import { useState } from 'preact/hooks';
import { FontAwesomeIcon } from '@fortawesome/react-fontawesome';
import { faSpinner } from '@fortawesome/free-solid-svg-icons/faSpinner';
import { Trans, useLingui } from '@lingui/react/macro';
import { machine } from '../../../services/ApiService.js';
import {
  CALIBRATION_PRESSURES,
  holdPhaseName,
  parseGrams,
  runRatio,
} from '../../../utils/manualPumpCalibration.js';
import { PrimaryButton, SecondaryButton } from '../Buttons.jsx';
import LogPanel from '../LogPanel.jsx';
import { startBlock } from '../../../utils/machineProcess.js';
import { startBlockText } from './runShot.js';
import { HOLD_SECONDS, STEP, useManualCalibration } from './useManualCalibration.js';

const SHORT_S = HOLD_SECONDS[STEP.SHORT];
const LONG_S = HOLD_SECONDS[STEP.LONG];

const connected = computed(() => machine.value.connected);
// A run does not start while the socket is down or another process runs.
const blocked = computed(() => startBlock(machine.value));
const live = computed(() => {
  const s = machine.value.status;
  return { pressure: s.currentPressure, pumpPower: s.currentPumpPower, process: s.process };
});

const STEPS_PER_PRESSURE = [STEP.SETUP, STEP.SHORT, STEP.LONG];

export default function ManualCalibration({ currentCoeffs, onApplied }) {
  const c = useManualCalibration({ currentCoeffs, onApplied });

  return (
    <div className='space-y-3'>
      {c.step === STEP.INTRO && (
        <Intro currentCoeffs={currentCoeffs} connected={connected.value} onBegin={c.begin} />
      )}
      {STEPS_PER_PRESSURE.includes(c.step) && <RunStep c={c} />}
      {c.step === STEP.RESULT && <PressureResult c={c} />}
      {c.step === STEP.SUMMARY && <Summary c={c} />}

      {c.error && (
        <div role='alert' className='alert alert-error text-sm'>
          <span>{c.error}</span>
        </div>
      )}
      {c.logs.length > 0 && <LogPanel logs={c.logs} />}
    </div>
  );
}

function Intro({ currentCoeffs, connected, onBegin }) {
  const { t } = useLingui();
  const [choice, setChoice] = useState('both');
  const chosen = choice === 'both' ? CALIBRATION_PRESSURES : [Number(choice)];
  return (
    <>
      <p className='text-base-content/70 text-sm'>
        <Trans>
          For a kitchen scale. For each pressure, a set-up run lets you turn the steam valve until
          the pressure holds; then the pump holds it for {SHORT_S} s and for {LONG_S} s, and you
          weigh the water from each run. The hold is timed from when the pressure is reached, and
          the difference between the two runs gives the flow.
        </Trans>
      </p>
      <div role='alert' className='alert alert-warning text-sm'>
        <span>
          <Trans>
            Fill the water tank before each pressure. Up to 10 g of water a second comes out at 1
            bar, so use a jug that holds at least 1 litre. The heater stays off during the runs, and
            the machine goes to Standby after each run.
          </Trans>
        </span>
      </div>
      <div className='bg-base-200 rounded-md p-3 text-sm'>
        <strong>
          <Trans>Current coefficients:</Trans>
        </strong>{' '}
        <span className='font-mono'>{currentCoeffs || '—'}</span>
      </div>
      <div className='flex flex-wrap items-center justify-end gap-3'>
        <select
          className='select select-bordered select-sm w-auto'
          aria-label={t`Pressures to calibrate`}
          value={choice}
          onChange={e => setChoice(e.target.value)}
        >
          <option value='both'>{t`1 bar and 9 bar`}</option>
          <option value='1'>{t`1 bar only`}</option>
          <option value='9'>{t`9 bar only`}</option>
        </select>
        <PrimaryButton
          onClick={() => onBegin(chosen)}
          disabled={!connected}
          title={connected ? undefined : t`Not connected to the machine`}
        >
          <Trans>Start calibration</Trans>
        </PrimaryButton>
      </div>
    </>
  );
}

function StepHeader({ c }) {
  const { t } = useLingui();
  const runTitle = seconds => t`${seconds} s run`;
  const titles = {
    [STEP.SETUP]: t`Set the steam valve`,
    [STEP.SHORT]: runTitle(SHORT_S),
    [STEP.LONG]: runTitle(LONG_S),
  };
  const number = STEPS_PER_PRESSURE.indexOf(c.step) + 1;
  const total = STEPS_PER_PRESSURE.length;
  const pressure = c.pressure;
  return (
    <div className='flex items-baseline justify-between'>
      <h3 className='font-semibold'>
        {pressure} bar · {titles[c.step]}
      </h3>
      <span className='text-base-content/60 text-xs'>{t`Step ${number} of ${total}`}</span>
    </div>
  );
}

function RunStep({ c }) {
  const { t } = useLingui();
  const pressure = c.pressure;
  const isSetup = c.step === STEP.SETUP;
  const holdSeconds = HOLD_SECONDS[c.step];
  const measured = isSetup ? null : c.run[c.step];
  const gramsText = isSetup ? '' : (c.grams[c.step] ?? '');
  const gramsValid = !Number.isNaN(parseGrams(gramsText));
  const canNext = isSetup ? !c.running : !c.running && measured && gramsValid;
  const holdTime = measured?.holdTime.toFixed(1);
  const holdPressure = measured?.holdPressure.toFixed(2);
  const estimated = measured?.pumped.toFixed(0);
  const ratio = measured ? runRatio(parseGrams(gramsText), measured.pumped) : Number.NaN;

  return (
    <>
      <StepHeader c={c} />
      <p className='text-base-content/70 text-sm'>
        {isSetup ? (
          <Trans>
            Put a cup under the steam wand and open the steam valve. Start the run, then turn the
            valve until the gauge holds {pressure} bar steadily, opened as far as it goes while the
            pressure still holds. Press Stop when it is steady. Do not touch the valve after this.
          </Trans>
        ) : (
          <Trans>
            Empty the jug, put it on the scale and tare it to 0 g, then put it under the steam wand.
            The run builds {pressure} bar and holds it for {holdSeconds} s. Do not touch the valve.
          </Trans>
        )}
      </p>

      {c.running && <LivePanel pressure={pressure} holdSeconds={holdSeconds} />}

      {measured && !c.running && (
        <div className='bg-base-200 space-y-2 rounded-md p-3 text-sm'>
          <div className='font-mono text-xs'>{t`Hold: ${holdTime} s at ${holdPressure} bar`}</div>
          <div className='flex flex-wrap items-center gap-x-6 gap-y-2'>
            <div>
              <Trans>Machine estimate</Trans>{' '}
              <span className='font-mono font-semibold'>{estimated} ml</span>
            </div>
            <label className='flex items-center gap-3'>
              <span>
                <Trans>Weight in the jug (g)</Trans>
              </span>
              <input
                type='text'
                inputMode='decimal'
                className='input input-bordered input-sm w-28'
                value={gramsText}
                onInput={e => c.setGrams(c.step, e.target.value)}
              />
            </label>
          </div>
          {Number.isFinite(ratio) && <RatioLine ratio={ratio} />}
        </div>
      )}
      {!c.running && blocked.value && (
        <p className='text-warning text-sm'>{startBlockText(blocked.value)}</p>
      )}
      {isSetup && c.setupDone && !c.running && (
        <p className='text-success text-sm'>
          <Trans>Set-up done. Leave the valve where it is.</Trans>
        </p>
      )}

      <div className='flex flex-wrap justify-end gap-3'>
        <SecondaryButton onClick={c.reset}>
          <Trans>Cancel</Trans>
        </SecondaryButton>
        {c.running ? (
          <button type='button' className='btn btn-error' onClick={c.stop}>
            <Trans>Stop</Trans>
          </button>
        ) : (
          <>
            <SecondaryButton
              onClick={c.start}
              disabled={!!blocked.value}
              title={startBlockText(blocked.value) ?? undefined}
            >
              {(isSetup ? c.setupDone : measured) ? t`Repeat run` : t`Start run`}
            </SecondaryButton>
            <PrimaryButton onClick={c.next} disabled={!canNext}>
              <Trans>Next</Trans>
            </PrimaryButton>
          </>
        )}
      </div>
    </>
  );
}

// One run of the pair: what the scale read, what the machine estimated, and their ratio.
function RunRow({ c, step }) {
  const { t } = useLingui();
  const run = c.run[step];
  const grams = parseGrams(c.grams[step]);
  if (!run || Number.isNaN(grams)) return null;
  const seconds = HOLD_SECONDS[step];
  const value = `${grams.toFixed(0)} g / ${run.pumped.toFixed(0)} ml = ${runRatio(grams, run.pumped).toFixed(2)}`;
  return <Row label={t`${seconds} s run: scale / estimate`} value={value} />;
}

// How far the machine's estimate is from the scale for one run, in words: 1 g of water is 1 ml.
function RatioLine({ ratio }) {
  const { t } = useLingui();
  const value = ratio.toFixed(2);
  const percent = Math.round(Math.abs(1 / ratio - 1) * 100);
  let verdict = t`The estimate matches the scale.`;
  if (percent >= 1) {
    verdict =
      ratio < 1
        ? t`The machine estimated ${percent} % more than the scale.`
        : t`The machine estimated ${percent} % less than the scale.`;
  }
  return (
    <div className='text-xs'>
      <span className='font-mono'>{t`Scale ÷ estimate: ${value}`}</span> · {verdict}
    </div>
  );
}

function LivePanel({ pressure, holdSeconds }) {
  const { t } = useLingui();
  const { pressure: current, pumpPower, process } = live.value;
  const holding = process?.a === 1 && process?.l === holdPhaseName(pressure);
  const held = holding ? Math.min(holdSeconds, Math.floor((process.pp || 0) / 1000)) : 0;
  const bar = Number.isFinite(current) ? current.toFixed(2) : '—';
  const power = Number.isFinite(pumpPower) ? Math.round(pumpPower) : '—';
  let state = t`Please wait...`;
  if (process?.a === 1) {
    if (holdSeconds === undefined) state = t`Turn the valve until the pressure holds`;
    else if (holding) state = t`Holding: ${held} of ${holdSeconds} s`;
    else state = t`Building pressure...`;
  }
  return (
    <div className='bg-neutral text-neutral-content flex items-center justify-between rounded-md p-3'>
      <div>
        <div className='font-mono text-3xl'>{bar} bar</div>
        <div className='text-xs opacity-70'>{t`Pump ${power} %`}</div>
      </div>
      <div className='flex items-center gap-2 text-sm'>
        <FontAwesomeIcon icon={faSpinner} spin />
        {state}
      </div>
    </div>
  );
}

function PressureResult({ c }) {
  const { t } = useLingui();
  const pressure = c.pressure;
  const r = c.result;
  const nextPressure = c.pressures[c.index + 1];
  return (
    <>
      <h3 className='font-semibold'>{t`${pressure} bar · Result`}</h3>
      {r && (
        <div className='bg-base-200 rounded-md p-3'>
          <div className='space-y-1 font-mono text-xs'>
            {[STEP.SHORT, STEP.LONG].map(step => (
              <RunRow key={step} c={c} step={step} />
            ))}
            <Row
              label={t`weighed (${LONG_S} s − ${SHORT_S} s run)`}
              value={`${r.grams.toFixed(1)} g`}
            />
            <Row label={t`pumped, estimated`} value={`${r.pumped.toFixed(1)} ml`} />
            <Row label={t`actual flow`} value={`${r.actualFlow.toFixed(3)} ml/s`} />
            <Row label={t`estimated flow`} value={`${r.estimatedFlow.toFixed(3)} ml/s`} />
            <Row label={t`factor`} value={r.factor.toFixed(4)} />
          </div>
        </div>
      )}
      <div className='flex flex-wrap justify-end gap-3'>
        <SecondaryButton onClick={c.reset}>
          <Trans>Cancel</Trans>
        </SecondaryButton>
        <SecondaryButton onClick={() => c.goTo(STEP.SHORT)}>
          <Trans>Repeat {SHORT_S} s run</Trans>
        </SecondaryButton>
        <SecondaryButton onClick={() => c.goTo(STEP.LONG)}>
          <Trans>Repeat {LONG_S} s run</Trans>
        </SecondaryButton>
        <PrimaryButton onClick={c.next}>
          {nextPressure === undefined ? t`Show coefficients` : t`Next: ${nextPressure} bar`}
        </PrimaryButton>
      </div>
    </>
  );
}

function Summary({ c }) {
  const { t } = useLingui();
  return (
    <>
      <h3 className='font-semibold'>{t`New coefficients`}</h3>
      {c.newCoeffs ? (
        <div className='border-primary bg-primary/10 rounded-md border p-3'>
          <div className='text-base-content/60 text-xs uppercase'>
            <Trans>Coefficients</Trans>
          </div>
          <div className='mt-1 flex items-baseline gap-3'>
            <span className='text-base-content/60 font-mono text-sm'>{c.fromCoeffs || '—'}</span>
            <span className='text-base-content/60'>→</span>
            <span className='text-primary font-mono text-2xl'>{c.newCoeffs}</span>
          </div>
          <p className='text-base-content/60 mt-2 text-xs'>
            <Trans>A pressure that was not measured keeps its coefficient.</Trans>
          </p>
        </div>
      ) : (
        <p className='text-sm'>
          <Trans>No pressure gave a result, so there is nothing to save.</Trans>
        </p>
      )}
      <div className='flex justify-end gap-3'>
        {c.saved ? (
          <PrimaryButton onClick={c.reset}>
            <Trans>Done</Trans>
          </PrimaryButton>
        ) : (
          <>
            <SecondaryButton onClick={c.reset}>
              <Trans>Discard</Trans>
            </SecondaryButton>
            <PrimaryButton onClick={c.apply} disabled={!c.newCoeffs || c.saving}>
              {c.saving && <FontAwesomeIcon icon={faSpinner} spin />}
              {c.saving ? t`Saving...` : t`Save to machine`}
            </PrimaryButton>
          </>
        )}
      </div>
    </>
  );
}

function Row({ label, value }) {
  return (
    <div className='flex justify-between'>
      <span className='text-base-content/60'>{label}</span>
      <span>{value}</span>
    </div>
  );
}
