import { computed } from '@preact/signals';
import { useContext, useEffect, useState } from 'preact/hooks';
import { Trans } from '@lingui/react/macro';
import PropTypes from 'prop-types';
import { ApiServiceContext, machine } from '../services/ApiService.js';
import { useProfileList } from '../services/hooks.js';
import {
  leftOverProfile,
  previousProfile,
  profileToPutBack,
  toolRuns,
} from '../utils/toolProfile.js';
import {
  MODE_STANDBY,
  SHOT_SAVED_POLL_DELAY_MS,
  SHOT_SAVED_POLL_RETRIES,
  SLOG_FETCH_DELAY_MS,
  SLOG_FETCH_RETRIES,
} from './PumpFlowCalibration/constants.js';
import { deleteProfile, restoreProfile } from './PumpFlowCalibration/manual/putBack.js';

// A run on another device also has its profile selected without a process: for a few seconds before its start, and
// after its end for as long as a recorded run waits for its shot and fetches it. The banner's button would end that run,
// so the wait outlasts those retries, with room for their requests.
const SETTLE_MS =
  SHOT_SAVED_POLL_RETRIES * SHOT_SAVED_POLL_DELAY_MS +
  SLOG_FETCH_RETRIES * SLOG_FETCH_DELAY_MS +
  10_000;

const leftOver = computed(() => leftOverProfile(machine.value, toolRuns.value));

function Banner({ id }) {
  const apiService = useContext(ApiServiceContext);
  const { profiles, invalidate } = useProfileList();
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState(null);
  const target = profileToPutBack(profiles, previousProfile());

  // As a run's own clean-up does. Once the machine reports the other profile the banner is gone, so a delete that is
  // refused after that leaves only an entry in the profile list.
  const putBack = async () => {
    setBusy(true);
    setError(null);
    try {
      apiService.send({ tp: 'req:change-mode', mode: MODE_STANDBY });
      if (await restoreProfile(apiService, target.id, setError)) {
        await deleteProfile(apiService, id, setError);
      }
    } catch (e) {
      setError(e.message);
    }
    setBusy(false);
    // Drops the deleted profile from the lists, or the one the machine no longer has from the offer.
    invalidate();
  };

  const label = target?.label;
  return (
    <div
      role='alert'
      className='alert alert-warning alert-vertical sm:alert-horizontal mb-4 text-sm'
    >
      <div>
        <Trans>
          A pump tool's run was cut off and left its profile selected, so the machine stays cold.
        </Trans>{' '}
        {/* An empty list is one that has not arrived: the tool's own profile is always in it. */}
        {!target && profiles.length > 0 && (
          <Trans>There is no other profile to brew with. Create one on the Profiles page.</Trans>
        )}
        {error && <p>{error}</p>}
      </div>
      {target && (
        <button
          type='button'
          className='btn btn-sm h-auto min-h-8 py-1'
          disabled={busy}
          onClick={putBack}
        >
          <Trans>Go to Standby and select {label}</Trans>
        </button>
      )}
    </div>
  );
}

Banner.propTypes = { id: PropTypes.string.isRequired };

// Shown on every page while the machine is left on a pump tool's profile. It asks instead of repairing by itself: a run
// may be starting on another device at that moment.
export function LeftOverProfileBanner() {
  const id = leftOver.value;
  const [settled, setSettled] = useState(false);
  useEffect(() => {
    if (!id) return undefined;
    const timer = setTimeout(() => setSettled(true), SETTLE_MS);
    return () => {
      clearTimeout(timer);
      setSettled(false);
    };
  }, [id]);
  return id && settled ? <Banner id={id} /> : null;
}
