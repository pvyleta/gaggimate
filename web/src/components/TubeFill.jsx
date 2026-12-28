import { computed } from '@preact/signals';
import { Trans, useLingui } from '@lingui/react/macro';
import PropTypes from 'prop-types';
import { machine } from '../services/ApiService.js';
import {
  TUBE_FILL_BLOCK,
  TUBE_FILL_MAX_C,
  TUBE_FILL_ML,
  TUBE_FILL_S,
  ranToEnd,
  tubeFillBlock,
  tubeFillProfile,
} from '../utils/tubeFill.js';
import { startBlockText } from './PumpFlowCalibration/manual/runShot.js';
import KeepPageOpen from './KeepPageOpen.jsx';
import LogPanel from './PumpFlowCalibration/LogPanel.jsx';
import { useToolRun } from './useToolRun.js';

const blocked = computed(() => tubeFillBlock(machine.value));

// Pushes the air out of the tube of a pressure sensor on a T-fitting (#497). On Settings > Calibration and in the setup
// wizard, where `disabled` keeps it from starting during one of the wizard's own tests.
export default function TubeFill({ disabled = false }) {
  const { t } = useLingui();
  const { running, busy, logs, start, stop } = useToolRun();
  const seconds = TUBE_FILL_S;
  const millilitres = TUBE_FILL_ML;
  const maxTemperature = TUBE_FILL_MAX_C;

  const blockText = block => {
    if (block === TUBE_FILL_BLOCK.TOO_HOT) return t`The boiler is above ${maxTemperature} °C.`;
    if (block === TUBE_FILL_BLOCK.WARM_UP) return t`The machine is warming up.`;
    return startBlockText(block);
  };

  const startFill = () =>
    start(tubeFillProfile(), {
      onEnd: ({ stopped, leftToOther, seenMs, elapsedMs }, log) => {
        if (leftToOther) return;
        if (stopped) log(t`Stopped. The machine is in Standby.`, 'warn');
        else if (ranToEnd(seenMs)) log(t`Tube filled. The machine is in Standby.`, 'ok');
        // Without a connection at its end, it may have been stopped at the machine.
        else if (ranToEnd(elapsedMs)) log(t`The run ended. The machine is in Standby.`, 'warn');
        else log(t`The run ended early. The machine is in Standby.`, 'warn');
      },
    });

  return (
    <div className='space-y-3'>
      <p className='text-sm opacity-70'>
        <Trans>
          Removes air from the tube of a pressure sensor on a T-fitting. Remove the portafilter and
          put a jug under the group head: {millilitres} ml in {seconds} seconds.
        </Trans>
      </p>
      {!running && blocked.value && (
        <p className='text-warning text-sm'>{blockText(blocked.value)}</p>
      )}
      {running && <KeepPageOpen />}
      {logs.length > 0 && <LogPanel logs={logs} />}
      <div className='flex justify-end'>
        {running ? (
          <button type='button' className='btn btn-error' onClick={stop}>
            <Trans>Stop</Trans>
          </button>
        ) : (
          <button
            type='button'
            className='btn btn-primary'
            disabled={disabled || busy || !!blocked.value}
            onClick={startFill}
          >
            <Trans>Start tube fill</Trans>
          </button>
        )}
      </div>
    </div>
  );
}

TubeFill.propTypes = { disabled: PropTypes.bool };
