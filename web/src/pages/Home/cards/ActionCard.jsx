import PropTypes from 'prop-types';
import { FontAwesomeIcon } from '@fortawesome/react-fontawesome';
import { useLingui } from '@lingui/react/macro';
import { getPrimaryIcon, getPrimaryLabel } from '../utils.js';
import { WarningIcon } from '../../../components/WarningIcon.jsx';
import { activeWarnings, WARNING_LEVEL } from '../../../utils/warnings.js';
import { useEffect, useState } from 'preact/hooks';
import TargetToggle from '../TargetToggle.jsx';
import Adjuster from '../Adjuster.jsx';
import { FlushButton } from '../FlushButton.jsx';
import { BoilerNotice } from '../BoilerNotice.jsx';

export function ActionCard({
  mode,
  isActive,
  isFinished,
  isBrewing,
  isGrinding,
  isFlushing,
  activate,
  deactivate,
  clear,
  startFlush,
  stopFlush,
  inCard = false,
  currentTemperature,
  targetTemperature,
  changeTarget,
  grindTarget,
  volumetricAvailable,
  grindTargetDuration,
  grindTargetVolume,
  raiseTarget,
  lowerTarget,
  warnings = [],
  systemMessage = '',
  brewHeld = false,
  flushHeld = false,
  tooHot = false,
  brewGuard = null,
  startCooling,
  groupWarming = false,
}) {
  const { t } = useLingui();
  const [preheated, setPreheated] = useState(false);
  const [coldAsked, setColdAsked] = useState(false);
  const targetC = Math.round(targetTemperature);
  const showPrimary = (mode === 1 && !brewHeld && !tooHot) || mode === 3 || mode === 4;
  const showStandby = mode === 0;
  const showSteam = mode === 2;

  const showFlush = isBrewing && (isFlushing || (!isActive && !isFinished && !flushHeld)); // stays mounted while held
  const grindValue =
    grindTarget === 1 && volumetricAvailable
      ? `${grindTargetVolume}g`
      : `${Math.round(grindTargetDuration / 1000)}s`;

  const handlePrimary = () => {
    if (isActive) deactivate();
    else if (isFinished) clear();
    else if (groupWarming && !coldAsked)
      setColdAsked(true); // the second press brews
    else {
      setColdAsked(false);
      activate();
    }
  };
  useEffect(() => {
    if (!groupWarming) setColdAsked(false);
  }, [groupWarming]);

  const primaryLabel = getPrimaryLabel(isActive, isFinished);
  const shownWarnings = showStandby ? [] : activeWarnings(warnings);

  useEffect(() => {
    setPreheated(false);
  }, [targetTemperature, mode]);
  useEffect(() => {
    if (Math.abs(targetTemperature - currentTemperature) < 5) setPreheated(true);
  }, [currentTemperature, targetTemperature]);

  return (
    <div
      className={`grid grid-cols-[1fr_auto_1fr] items-center ${inCard ? '' : 'card bg-base-100 rounded-xl p-3'}`}
    >
      {isGrinding && (
        <div className='col-span-full mb-4 flex flex-col gap-4'>
          <div className='flex justify-center'>
            <TargetToggle value={grindTarget ? 1 : 0} onChange={changeTarget} />
          </div>
          <Adjuster
            label={t`Grind target`}
            value={grindValue}
            onDecrease={lowerTarget}
            onIncrease={raiseTarget}
          />
        </div>
      )}
      {!showStandby && (
        <div className='flex items-center justify-start gap-2' aria-label={t`Active warnings`}>
          {shownWarnings.map(w => (
            <WarningIcon
              key={w.key}
              icon={w.icon}
              title={w.label}
              className={`text-xl ${w.level === WARNING_LEVEL.ERROR ? 'text-error' : 'text-warning'}`}
            />
          ))}
        </div>
      )}
      {showPrimary && (
        <button
          type='button'
          className='btn btn-circle btn-lg btn-primary'
          onClick={handlePrimary}
          aria-label={primaryLabel}
          title={primaryLabel}
        >
          <FontAwesomeIcon icon={getPrimaryIcon(isActive, isFinished)} className='text-2xl' />
        </button>
      )}
      {showStandby && (
        <span className='text-base-content/70 col-span-full py-2 text-center text-sm'>
          {systemMessage || t`Machine is ready, wake up to use`}
        </span>
      )}
      {brewHeld && !tooHot && (
        <span className='text-warning col-span-full py-2 text-center text-sm font-medium'>
          {t`Boost warm-up. Shots once it cools to ${targetC} °C.`}
        </span>
      )}
      {groupWarming && !brewHeld && (
        <span className='text-warning col-span-full py-2 text-center text-sm font-medium'>
          {coldAsked ? t`Group not warm yet. Press again to brew.` : t`Group warming up.`}
        </span>
      )}
      {isBrewing && brewGuard && (
        <BoilerNotice
          guard={brewGuard}
          temperature={currentTemperature}
          target={targetTemperature}
          isActive={isActive || isFinished}
          startCooling={startCooling}
        />
      )}
      {showSteam && (
        <span className='text-base-content/70 py-2 text-sm'>
          {!preheated ? t`Preheating...` : t`Ready to steam, open wand`}
        </span>
      )}
      {!showStandby && (
        <div className='flex justify-end'>
          {showFlush && (
            <FlushButton
              className='btn btn-ghost btn-sm text-base-content/60 hover:text-base-content rounded-full text-sm'
              isFlushing={isFlushing}
              startFlush={startFlush}
              stopFlush={stopFlush}
            />
          )}
        </div>
      )}
    </div>
  );
}

ActionCard.propTypes = {
  mode: PropTypes.number.isRequired,
  isActive: PropTypes.bool.isRequired,
  isFinished: PropTypes.bool.isRequired,
  isBrewing: PropTypes.bool.isRequired,
  isGrinding: PropTypes.bool.isRequired,
  isGrindAvailable: PropTypes.bool.isRequired,
  isFlushing: PropTypes.bool.isRequired,
  activate: PropTypes.func.isRequired,
  deactivate: PropTypes.func.isRequired,
  clear: PropTypes.func.isRequired,
  startFlush: PropTypes.func.isRequired,
  stopFlush: PropTypes.func.isRequired,
  inCard: PropTypes.bool,
  warnings: PropTypes.array,
  systemMessage: PropTypes.string,
  brewHeld: PropTypes.bool,
  flushHeld: PropTypes.bool,
  tooHot: PropTypes.bool,
  brewGuard: PropTypes.object,
  startCooling: PropTypes.func,
  groupWarming: PropTypes.bool,
};
