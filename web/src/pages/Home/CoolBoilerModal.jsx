import PropTypes from 'prop-types';
import { createPortal } from 'preact/compat';
import { Trans, useLingui } from '@lingui/react/macro';

// Asked before every cooling: steam and hot water come out of the wand as soon as the valve is open.
export function CoolBoilerModal({ boiler, target, onBack, onStart }) {
  const { t } = useLingui();
  return createPortal(
    <div
      className='modal modal-open z-[10000]'
      role='dialog'
      aria-modal='true'
      aria-labelledby='cool-boiler-title'
    >
      <div className='modal-box'>
        <h3 id='cool-boiler-title' className='text-lg font-bold'>
          <Trans>Cool the boiler</Trans>
        </h3>
        <p className='py-2 text-sm'>
          <Trans>Open the steam wand slowly into a jug.</Trans>
        </p>
        <p className='text-sm font-medium'>
          <Trans>
            Boiler {boiler} °C, stops at {target} °C.
          </Trans>
        </p>
        <div className='modal-action'>
          <button type='button' className='btn' onClick={onBack}>
            <Trans>Back</Trans>
          </button>
          <button type='button' className='btn btn-primary' onClick={onStart}>
            <Trans>Start cooling</Trans>
          </button>
        </div>
      </div>
      <button type='button' className='modal-backdrop' aria-label={t`Close`} onClick={onBack} />
    </div>,
    document.body,
  );
}

CoolBoilerModal.propTypes = {
  boiler: PropTypes.number.isRequired,
  target: PropTypes.number.isRequired,
  onBack: PropTypes.func.isRequired,
  onStart: PropTypes.func.isRequired,
};
