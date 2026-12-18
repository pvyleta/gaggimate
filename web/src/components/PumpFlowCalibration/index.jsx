import { computed } from '@preact/signals';
import { useState } from 'preact/hooks';
import { Trans } from '@lingui/react/macro';
import { machine } from '../../services/ApiService.js';
import { calibrationBlock } from '../../utils/calibrationRun.js';
import { PHASE } from './constants.js';
import IdleSection from './IdleSection.jsx';
import LogPanel from './LogPanel.jsx';
import Footer from './Footer.jsx';
import ResultsPanel from './ResultsPanel.jsx';
import { usePumpFlowCalibration } from './usePumpFlowCalibration.js';
import KitchenScaleCalibration from './KitchenScaleCalibration.jsx';

const blocked = computed(calibrationBlock);

// The water is weighed either by a Bluetooth scale the module reads during the shot, or by hand on a kitchen scale
// after each run. Both stay mounted, so switching does not interrupt a run.
export default function PumpFlowCalibration({ currentCoeffs, onApplied }) {
  const [kitchenScale, setKitchenScale] = useState(() => !machine.value.status.bluetoothConnected);
  const scaleButton = (isKitchenScale, label) => (
    <button
      type='button'
      className={`join-item btn btn-sm ${kitchenScale === isKitchenScale ? 'btn-primary' : 'btn-outline'}`}
      onClick={() => setKitchenScale(isKitchenScale)}
    >
      {label}
    </button>
  );
  return (
    <div className='p-4'>
      <div className='join mb-4'>
        {scaleButton(false, <Trans>Bluetooth scale</Trans>)}
        {scaleButton(true, <Trans>Kitchen scale</Trans>)}
      </div>
      <div className={kitchenScale ? 'hidden' : ''}>
        <BluetoothCalibration currentCoeffs={currentCoeffs} onApplied={onApplied} />
      </div>
      <div className={kitchenScale ? '' : 'hidden'}>
        <KitchenScaleCalibration currentCoeffs={currentCoeffs} onApplied={onApplied} />
      </div>
    </div>
  );
}

function BluetoothCalibration({ currentCoeffs, onApplied }) {
  const { phase, logs, results, saving, saved, start, apply, reset } = usePumpFlowCalibration({
    currentCoeffs,
    onApplied,
  });

  return (
    <div>
      {phase === PHASE.IDLE && <IdleSection currentCoeffs={currentCoeffs} />}

      {logs.length > 0 && <LogPanel logs={logs} />}

      {phase === PHASE.DONE && results && <ResultsPanel results={results} />}

      <Footer
        phase={phase}
        saving={saving}
        saved={saved}
        blocked={blocked.value}
        onStart={start}
        onApply={apply}
        onClose={() => reset()}
      />
    </div>
  );
}
