import { useState, useEffect, useCallback, useContext, useRef } from 'preact/hooks';
import { Trans, useLingui } from '@lingui/react/macro';
import { computed, effect } from '@preact/signals';
import { ApiServiceContext, machine } from '../../../services/ApiService.js';
import { OverviewChart } from '../../../components/OverviewChart.jsx';
import { Spinner } from '../../../components/Spinner.jsx';
import Section from '../../../components/Card.jsx';
import PumpFlowCalibration from '../../../components/PumpFlowCalibration/index.jsx';
import BoilerCooling from '../../../components/BoilerCooling.jsx';
import TubeFill from '../../../components/TubeFill.jsx';
import { SettingsFormField } from '../../../components/SettingsFormField.jsx';
import { MACHINE_PROFILES, parseProfileSelection } from '../../../utils/machineProfiles.js';
import {
  DEFAULT_HEATER_WATTAGE,
  MIN_HEATER_WATTAGE,
  MAX_HEATER_WATTAGE,
  heaterWattageFromSelection,
} from '../../../utils/heaterWattage.js';

const system = computed(() => machine.value.status.system);
const MODE_STANDBY = 0;

export function CalibrationTab({ formData, setField }) {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);

  // Autotune state
  const [autotuneActive, setAutotuneActive] = useState(false);
  const [autotuneResult, setAutotuneResult] = useState(null);
  const [autotuneFailed, setAutotuneFailed] = useState(false);
  const [autotuneTime, setAutotuneTime] = useState(120);
  const [autotuneSamples, setAutotuneSamples] = useState(6);
  const [autotuneWattage, setAutotuneWattage] = useState(DEFAULT_HEATER_WATTAGE);
  // The module holds an autotune back until the boiler has rested; until it starts it can still be called off.
  const autotuneWaiting = !!system.value?.autotuneWaiting;
  const autotuneCancelled = useRef(false);
  const selection = parseProfileSelection(formData.machineProfileSelection);
  const profileWattage = heaterWattageFromSelection(selection, MACHINE_PROFILES);

  // A newly selected profile without a wattage of its own gets the default, not the previous profile's number. The first
  // load of the settings is not a new selection, so a number typed before it stays.
  const selectedId =
    formData.machineProfileSelection === undefined ? undefined : (selection?.id ?? '');
  const previousId = useRef(selectedId);
  useEffect(() => {
    const changed = previousId.current !== undefined && previousId.current !== selectedId;
    previousId.current = selectedId;
    if (profileWattage !== undefined) setAutotuneWattage(profileWattage);
    else if (changed) setAutotuneWattage(DEFAULT_HEATER_WATTAGE);
  }, [selectedId, profileWattage]);

  const onStartAutotune = useCallback(() => {
    apiService.send({
      tp: 'req:autotune-start',
      time: autotuneTime,
      samples: autotuneSamples,
      wattage: autotuneWattage,
    });
    autotuneCancelled.current = false;
    setAutotuneFailed(false);
    setAutotuneResult(null);
    setAutotuneActive(true);
  }, [autotuneTime, autotuneSamples, autotuneWattage, apiService]);

  // The machine is in Standby already: asking for it again only ends the wait. The module ignores it once the autotune runs.
  const onCancelAutotune = useCallback(() => {
    autotuneCancelled.current = true;
    apiService.send({ tp: 'req:change-mode', mode: MODE_STANDBY });
  }, [apiService]);

  // One that waits also shows on a page opened after it was asked for.
  useEffect(() => {
    if (!autotuneWaiting) return;
    setAutotuneFailed(false);
    setAutotuneResult(null);
    setAutotuneActive(true);
  }, [autotuneWaiting]);

  // It started before the cancel arrived, so a failure from here on is a real one. A signal effect runs as the status
  // arrives; a hook's effect runs only after the next paint, and the failure can come before that.
  useEffect(
    () =>
      effect(() => {
        const { state, autotuneWaiting: waiting } = system.value ?? {};
        if (state === 'autotuning' && !waiting) autotuneCancelled.current = false;
      }),
    [],
  );

  useEffect(() => {
    const resultListener = apiService.on('evt:autotune-result', msg => {
      setAutotuneActive(false);
      setAutotuneFailed(false);
      setAutotuneResult(msg.pid);
    });
    const failedListener = apiService.on('evt:autotune-failed', () => {
      setAutotuneActive(false);
      setAutotuneResult(null);
      setAutotuneFailed(!autotuneCancelled.current);
      autotuneCancelled.current = false;
    });
    return () => {
      apiService.off('evt:autotune-result', resultListener);
      apiService.off('evt:autotune-failed', failedListener);
    };
  }, [apiService]);

  return (
    <div className='space-y-4 sm:space-y-6 lg:grid lg:grid-cols-2 lg:gap-4'>
      {/* PID Autotune Section */}
      <Section title={t`PID Autotune`} className='h-full'>
        {autotuneActive && (
          <div className='space-y-4'>
            <div className='w-full'>
              <OverviewChart />
            </div>
            <div className='flex flex-col items-center justify-center space-y-4 py-4'>
              <div className='flex items-center space-x-3'>
                <Spinner size={8} />
                <span className='text-base-content text-lg font-medium'>
                  {autotuneWaiting ? (
                    <Trans>Autotune starts once the boiler has rested for a minute</Trans>
                  ) : (
                    <Trans>Autotune in Progress</Trans>
                  )}
                </span>
              </div>
              <div className='alert alert-warning max-w-md'>
                <span>
                  <Trans>
                    The boiler will heat at full power until its temperature inflection is detected,
                    then the SIMC tuning rule derives PID gains. Typically 1–3 minutes depending on
                    machine.
                  </Trans>
                </span>
              </div>
              {autotuneWaiting && (
                <button type='button' className='btn btn-outline' onClick={onCancelAutotune}>
                  <Trans>Cancel</Trans>
                </button>
              )}
            </div>
          </div>
        )}

        {autotuneResult && (
          <div className='space-y-4 text-center'>
            <div className='alert alert-success mx-auto max-w-md'>
              <div>
                <h3 className='font-bold'>
                  <Trans>Autotune Complete!</Trans>
                </h3>
                <div className='text-sm'>
                  <Trans>Your new PID values have been saved successfully.</Trans>
                </div>
              </div>
            </div>
            <div className='mockup-code bg-base-200 mx-auto max-w-md'>
              <pre data-prefix='$'>
                <code>{autotuneResult}</code>
              </pre>
            </div>
            <button
              type='button'
              className='btn btn-outline btn-sm mt-2'
              onClick={() => setAutotuneResult(null)}
            >
              <Trans>Dismiss</Trans>
            </button>
          </div>
        )}

        {autotuneFailed && (
          <div className='space-y-4 text-center'>
            <div className='alert alert-error mx-auto max-w-md'>
              <div>
                <h3 className='font-bold'>
                  <Trans>Autotune Failed</Trans>
                </h3>
                <div className='text-sm'>
                  <Trans>
                    No valid gains were produced. Your existing PID settings have been preserved.
                    Try increasing Test Duration or confirm the boiler was cold at start.
                  </Trans>
                </div>
              </div>
            </div>
            <button
              type='button'
              className='btn btn-outline btn-sm mt-2'
              onClick={() => setAutotuneFailed(false)}
            >
              <Trans>Retry</Trans>
            </button>
          </div>
        )}

        {!autotuneActive && !autotuneResult && !autotuneFailed && (
          <div className='space-y-4'>
            <div className='alert alert-warning'>
              <span>
                <Trans>
                  Please ensure the boiler temperature is below 50°C before starting the autotune
                  process.
                </Trans>
              </span>
            </div>

            <div className='grid grid-cols-1 gap-4 sm:grid-cols-3'>
              <SettingsFormField
                label={t`Test Duration (seconds)`}
                htmlFor='testTime'
                helpText={t`Upper bound on the identification test. Most espresso boilers resolve within 60–120 s. Extend if Autotune fails before peak slope is detected.`}
                noMargin
              >
                <input
                  id='testTime'
                  type='number'
                  min='30'
                  max='300'
                  className='input input-bordered w-full'
                  value={autotuneTime}
                  onChange={e => setAutotuneTime(Number.parseInt(e.target.value, 10) || 0)}
                  placeholder='120'
                />
              </SettingsFormField>
              <SettingsFormField
                label={t`Slope Window`}
                htmlFor='slopeWindow'
                helpText={t`Moving-window length (samples) used for slope estimation. Larger values smooth MAX31855 quantisation but lag the inflection. 6 is the sweet spot.`}
                noMargin
              >
                <input
                  id='slopeWindow'
                  type='number'
                  min='4'
                  max='20'
                  className='input input-bordered w-full'
                  value={autotuneSamples}
                  onChange={e => setAutotuneSamples(Number.parseInt(e.target.value, 10) || 4)}
                  placeholder='6'
                />
              </SettingsFormField>
              <SettingsFormField
                label={t`Heater Wattage (W)`}
                htmlFor='heaterWattage'
                helpText={t`Heater wattage in Watts (e.g. Gaggia Classic: 1360 W, Rancilio Silvia 120V: 950W, Rancilio Silvia 230V: 1100W).`}
                noMargin
              >
                <input
                  id='heaterWattage'
                  type='number'
                  min={MIN_HEATER_WATTAGE}
                  max={MAX_HEATER_WATTAGE}
                  className='input input-bordered w-full'
                  value={autotuneWattage}
                  onChange={e => setAutotuneWattage(Number.parseInt(e.target.value, 10) || 0)}
                  placeholder={DEFAULT_HEATER_WATTAGE}
                />
              </SettingsFormField>
            </div>

            <div className='pt-2'>
              <button
                type='button'
                className='btn btn-primary'
                onClick={onStartAutotune}
                disabled={
                  autotuneTime < 30 ||
                  autotuneTime > 300 ||
                  autotuneSamples < 4 ||
                  autotuneSamples > 20 ||
                  autotuneWattage < MIN_HEATER_WATTAGE ||
                  autotuneWattage > MAX_HEATER_WATTAGE
                }
              >
                <Trans>Start Autotune</Trans>
              </button>
            </div>
          </div>
        )}
      </Section>

      {/* Pump Flow Tuning Section */}
      <Section title={t`Pump Flow Calibration`} className='h-full'>
        <PumpFlowCalibration
          currentCoeffs={formData.pumpModelCoeffs}
          onApplied={coeffs => setField('pumpModelCoeffs', coeffs)}
        />
      </Section>

      {/* Not on a firmware that cannot cool this far. */}
      {(machine.value.status.brewGuard?.coolingGoal ?? null) !== null && (
        <Section title={t`Cool the boiler`} className='h-full'>
          <BoilerCooling />
        </Section>
      )}

      {machine.value.capabilities.pressure && (
        <Section title={t`Tube fill`} className='h-full'>
          <div className='p-4'>
            <TubeFill />
          </div>
        </Section>
      )}
    </div>
  );
}
