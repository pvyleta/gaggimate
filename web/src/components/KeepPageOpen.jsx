import { Trans } from '@lingui/react/macro';

// While a pump tool runs: this page puts the machine in Standby and the previous profile back at the end (#513).
export default function KeepPageOpen() {
  return (
    <p className='text-warning text-sm'>
      <Trans>Keep this page open until it ends.</Trans>
    </p>
  );
}
