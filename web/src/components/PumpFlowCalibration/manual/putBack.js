import { effect } from '@preact/signals';
import { t } from '@lingui/core/macro';
import { machine } from '../../../services/ApiService.js';
import {
  previousProfile,
  profileToPutBack,
  rememberPreviousProfile,
} from '../../../utils/toolProfile.js';

// Putting the machine back after a tool's run: used by the run's own clean-up (runShot.js) and, for a run whose page
// died, by LeftOverProfileBanner. `log(message, tone)` tells the user what the machine refused.

// Its rejection means that the connection was lost or that no answer came in time, so that this request and the sends
// before it may not have reached the module; its answer means that they did, because the module handles messages in
// order.
const requestWhileConnected = (apiService, message) =>
  new Promise((resolve, reject) => {
    const dispose = effect(() => {
      if (!machine.value.connected) reject(new Error(t`Not connected to the machine`));
    });
    apiService.request(message).then(resolve, reject).finally(dispose);
  });

export const restoreFailed = (message, log) =>
  log(t`Could not restore previous profile: ${message}`, 'warn');

// Selects the profile with this id or, without one, the best the machine has. Returns whether one is selected now.
export async function restoreProfile(apiService, id, log) {
  let target = id;
  if (!target) {
    // Never leave the machine on the tool's profile, which is about to be deleted.
    const list = await requestWhileConnected(apiService, { tp: 'req:profiles:list' });
    if (list?.error) {
      restoreFailed(list.error, log);
      return false;
    }
    target = profileToPutBack(list?.profiles ?? [], previousProfile())?.id;
  }
  if (!target) {
    log(t`No other profile found to switch back to.`, 'warn');
    return false;
  }
  const response = await requestWhileConnected(apiService, {
    tp: 'req:profiles:select',
    id: target,
  });
  if (response?.error) {
    restoreFailed(response.error, log);
    return false;
  }
  rememberPreviousProfile(null);
  return true;
}

export async function deleteProfile(apiService, id, log) {
  const response = await requestWhileConnected(apiService, { tp: 'req:profiles:delete', id });
  if (response?.error) {
    const message = response.error;
    log(t`Could not delete calibration profile: ${message}`, 'warn');
  }
}
