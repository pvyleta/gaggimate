import { computed } from '@preact/signals';
import { useState } from 'preact/hooks';
import { Trans } from '@lingui/react/macro';
import { machine } from '../../services/ApiService.js';
import { startBlock } from '../../utils/machineProcess.js';
import { PHASE } from './constants.js';
import IdleSection from './IdleSection.jsx';
import LogPanel from './LogPanel.jsx';
import Footer from './Footer.jsx';
import ResultsPanel from './ResultsPanel.jsx';
import { usePumpFlowCalibration } from './usePumpFlowCalibration.js';
import ManualCalibration from './manual/ManualCalibration.jsx';

// A run does not start while the socket is down or another process runs.
const blocked = computed(() => startBlock(machine.value));

// Two ways to weigh the water: a Bluetooth scale the module reads during the shot, or a kitchen scale read by hand
// after each run (#299). Both stay mounted, so switching does not interrupt a run.
export default function PumpFlowCalibration({ currentCoeffs, onApplied }) {
  const [manual, setManual] = useState(() => !machine.value.status.bluetoothConnected);
  const modeButton = (isManual, label) => (
    <button
      type='button'
      className={`join-item btn btn-sm ${manual === isManual ? 'btn-primary' : 'btn-outline'}`}
      onClick={() => setManual(isManual)}
    >
      {label}
    </button>
  );
  return (
    <div className='p-4'>
      <div className='join mb-4'>
        {modeButton(false, <Trans>Bluetooth scale</Trans>)}
        {modeButton(true, <Trans>Kitchen scale</Trans>)}
      </div>
      <div className={manual ? 'hidden' : ''}>
        <BluetoothCalibration currentCoeffs={currentCoeffs} onApplied={onApplied} />
      </div>
      <div className={manual ? '' : 'hidden'}>
        <ManualCalibration currentCoeffs={currentCoeffs} onApplied={onApplied} />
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

      {phase === PHASE.DONE && results && (
        <ResultsPanel results={results} currentCoeffs={currentCoeffs} />
      )}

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
