// Whether the module keeps drinks (#381). Only builds with the drinks home answer req:drinks:list; others never
// answer it, so a probe that gets no reply in time reads as no.
import { computed, signal, useSignalEffect } from '@preact/signals';
import { machine } from './ApiService.js';
import { useApiService } from './hooks.js';

const PROBE_TIMEOUT_MS = 5000;

const connected = computed(() => machine.value.connected);
// null until a probe on this connection has answered.
export const drinksSupported = signal(null);
// Counts connections, so a probe from a dropped one does not answer for the next.
let generation = 0;
let probing = -1;

const RETRY_MS = 10000;
const NO_REPLY = 'no reply';
// The module answers this when it was built with drinks but cannot keep them; any other error (an update in
// progress, say) passes, so the probe asks again.
const UNAVAILABLE = 'Drinks unavailable';

const probe = apiService => {
  if (probing === generation) return;
  const mine = (probing = generation);
  let timer;
  const timeout = new Promise((_, reject) => {
    timer = setTimeout(() => reject(new Error(NO_REPLY)), PROBE_TIMEOUT_MS);
  });
  const settle = supported => {
    if (mine !== generation) return;
    if (supported !== null) drinksSupported.value = supported;
    else
      setTimeout(
        () => mine === generation && drinksSupported.value === null && probe(apiService),
        RETRY_MS,
      );
  };
  Promise.race([apiService.request({ tp: 'req:drinks:list' }), timeout])
    .then(response => {
      if (!response?.error) settle(true);
      else settle(response.error === UNAVAILABLE ? false : null);
    })
    .catch(e => settle(e?.message === NO_REPLY ? false : null))
    .finally(() => {
      clearTimeout(timer);
      if (probing === mine) probing = -1;
    });
};

export const useDrinksSupported = () => {
  const apiService = useApiService();
  useSignalEffect(() => {
    // Another machine (the app) or a new firmware may answer differently, so each connection asks again.
    if (!connected.value) {
      generation++;
      drinksSupported.value = null;
    } else if (drinksSupported.value === null) probe(apiService);
  });
  return drinksSupported.value === true;
};
