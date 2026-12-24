import PropTypes from 'prop-types';
import { useEffect, useState } from 'preact/hooks';
import { Trans, useLingui } from '@lingui/react/macro';
import { hotDegrees, minutesLeft } from '../../utils/brewGuard.js';
import { CoolBoilerModal } from './CoolBoilerModal.jsx';

function useResultText(result) {
  const { t } = useLingui();
  if (result === 'cooled') return t`Cooled. Close the wand.`;
  if (result === 'stopped') return t`Cooling stopped. Close the wand.`;
  if (result === 'stalled') return t`Stopped, not cooling. Check the wand and the tank.`;
  if (result === 'timed-out') return t`Stopped after 60 s, not cool yet. Check the tank.`;
  if (result === 'tank-low') return t`Cooling stopped, tank low. Close the wand.`;
  return null;
}

// Below the brew button: a boiler too hot to brew, and cooling it through the steam wand (utils/brewGuard.js).
export function BoilerNotice({ guard, temperature, target, isActive, startCooling }) {
  const { t } = useLingui();
  const [asking, setAsking] = useState(false);
  const [dismissed, setDismissed] = useState(false);
  const resultText = useResultText(guard.result);
  const possible = guard.cooling === 'possible';

  useEffect(() => {
    if (!possible) setAsking(false);
  }, [possible]);
  useEffect(() => setDismissed(false), [guard.result]);

  const line = 'text-warning text-center text-sm font-medium';
  if (guard.cooling === 'running') {
    const left = guard.coolingSecondsLeft;
    const degrees = Math.round(temperature);
    return (
      <p className={`${line} col-span-full py-2`} role='status'>
        {left === null
          ? t`Cooling: ${degrees} °C`
          : t`Cooling: ${degrees} °C, about ${left} s left`}
      </p>
    );
  }
  if (isActive) return null;

  const tooHot = guard.hold === 'too-hot';
  const degrees = hotDegrees(temperature);
  const limit = guard.limit;
  const minutes = minutesLeft(guard.secondsToLimit);
  const showResult = resultText && !dismissed;
  if (!tooHot && !possible && guard.cooling !== 'tank-low' && !showResult) return null;
  return (
    <div className='col-span-full flex flex-col items-center gap-2 py-2'>
      {showResult && (
        <p className={line} role='status'>
          {resultText}{' '}
          <button type='button' className='btn btn-ghost btn-xs' onClick={() => setDismissed(true)}>
            <Trans>OK</Trans>
          </button>
        </p>
      )}
      {tooHot && (
        <p className={line}>
          {minutes === null
            ? t`Too hot to brew: ${degrees} °C. Wait for ${limit} °C.`
            : t`Too hot to brew: ${degrees} °C. Wait for ${limit} °C, about ${minutes} min.`}
        </p>
      )}
      {guard.cooling === 'tank-low' && (
        <p className={line}>
          <Trans>Fill the tank to cool the boiler.</Trans>
        </p>
      )}
      {possible && (
        <button type='button' className='btn btn-primary btn-sm' onClick={() => setAsking(true)}>
          <Trans>Cool the boiler</Trans>
        </button>
      )}
      {asking && (
        <CoolBoilerModal
          boiler={Math.round(temperature)}
          target={Math.round(target)}
          onBack={() => setAsking(false)}
          onStart={() => {
            setAsking(false);
            startCooling();
          }}
        />
      )}
    </div>
  );
}

BoilerNotice.propTypes = {
  guard: PropTypes.object.isRequired,
  temperature: PropTypes.number,
  target: PropTypes.number,
  isActive: PropTypes.bool.isRequired,
  startCooling: PropTypes.func.isRequired,
};
