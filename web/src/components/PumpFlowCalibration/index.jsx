import { computed } from '@preact/signals';
import { useState } from 'preact/hooks';
import { Trans } from '@lingui/react/macro';
import { machine } from '../../services/ApiService.js';
import { startBlock } from '../../utils/machineProcess.js';
import { PHASE } from './constants.js';
import KeepPageOpen from '../KeepPageOpen.jsx';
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
  // The wizard has the card for itself once it started.
  const [wizardOpen, setWizardOpen] = useState(false);
  const modeButton = (isManual, label) => (
    <button
      type='button'
      className={`join-item btn btn-sm ${manual === isManual ? 'btn-primary' : 'btn-outline'}`}
      aria-pressed={manual === isManual}
      onClick={() => setManual(isManual)}
    >
      {label}
    </button>
  );
  return (
    <div className='p-4'>
      {!wizardOpen && (
        <div className='join mb-4'>
          {modeButton(false, <Trans>Bluetooth scale</Trans>)}
          {modeButton(true, <Trans>Kitchen scale</Trans>)}
        </div>
      )}
      <div className={manual ? 'hidden' : ''}>
        <BluetoothCalibration currentCoeffs={currentCoeffs} onApplied={onApplied} />
      </div>
      <div className={manual ? '' : 'hidden'}>
        <ManualCalibration onApplied={onApplied} onOpenChange={setWizardOpen} />
      </div>
    </div>
  );
}

function BluetoothCalibration({ currentCoeffs, onApplied }) {
  const { phase, logs, results, saving, saved, start, stop, apply, reset } = usePumpFlowCalibration(
    { onApplied },
  );

  return (
    <div>
      {phase === PHASE.IDLE && <IdleSection currentCoeffs={currentCoeffs} />}

      {(phase === PHASE.RUNNING || phase === PHASE.ANALYZING) && <KeepPageOpen />}

      {logs.length > 0 && <LogPanel logs={logs} />}

      {phase === PHASE.DONE && results && <ResultsPanel results={results} />}

      <Footer
        phase={phase}
        saving={saving}
        saved={saved}
        blocked={blocked.value}
        onStart={start}
        onStop={stop}
        onApply={apply}
        onClose={() => reset()}
      />
    </div>
  );
}
