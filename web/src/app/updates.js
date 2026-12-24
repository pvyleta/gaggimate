import { signal } from '@preact/signals';
import { appSettings } from './appSettings.js';

// Web bundles are published next to the firmware: stable on the latest release, nightly on the nightly pre-release.
// A fork's build reads its own repository's releases (APP_RELEASE_REPO at build time); it has no nightly pre-release,
// so that channel finds nothing there and the app stays on its running bundle.
const RELEASES_URL = `https://github.com/${import.meta.env.APP_RELEASE_REPO}/releases`;
const MANIFEST_URLS = {
  stable: `${RELEASES_URL}/latest/download/app-web.json`,
  nightly: `${RELEASES_URL}/download/nightly/app-web.json`,
};
const FAILED_KEY = 'gaggimate.failedBundle';
// The fork's own app (the `fork` build type in web/android/app/build.gradle) and the form of its versions, X.Y.Z.N.
const FORK_APP_ID = 'eu.gaggimate.mobile.mateuino';
const FORK_APP_VERSION = /^\d+(\.\d+){3}$/;

// Version of the web bundle that is running right now (stamped at build time).
export const bundleVersion = import.meta.env.BUNDLE_VERSION;
// Version downloaded and waiting to be applied on the next background, if any.
export const pendingUpdate = /* @__PURE__ */ signal(null);
// True when the channel's bundle was refused because it needs a newer version of the app itself.
export const needsNewerApp = /* @__PURE__ */ signal(false);

let checking = false;

// Confirms the running bundle works; without it the updater rolls back to the previous bundle.
export async function markBundleHealthy() {
  const { CapacitorUpdater } = await import('@capgo/capacitor-updater');
  await CapacitorUpdater.notifyAppReady();
  // Remember a bundle that had to be rolled back so it isn't downloaded again.
  await CapacitorUpdater.addListener('updateFailed', async ({ bundle }) => {
    const { Preferences } = await import('@capacitor/preferences');
    await Preferences.set({ key: FAILED_KEY, value: bundle.version });
  });
}

// Downloads the channel's bundle when it differs from the running one; it applies on the next background.
export async function checkForUpdate() {
  if (checking) return;
  checking = true;
  try {
    const channel = appSettings.value.updateChannel;
    const response = await fetch(MANIFEST_URLS[channel], {
      headers: { 'Cache-Control': 'no-cache' },
    });
    if (!response.ok) return;
    const manifest = await response.json();
    if (!manifest?.version || !manifest.url || !manifest.checksum) return;
    const known = manifest.version === bundleVersion || manifest.version === pendingUpdate.value;
    needsNewerApp.value = !known && !(await nativeSupports(manifest));
    if (known || needsNewerApp.value) return;

    const { Preferences } = await import('@capacitor/preferences');
    const { value: failed } = await Preferences.get({ key: FAILED_KEY });
    if (failed === manifest.version) return;

    const { CapacitorUpdater } = await import('@capgo/capacitor-updater');
    const { bundles } = await CapacitorUpdater.list();
    const bundle =
      bundles.find(b => b.version === manifest.version && b.status !== 'error') ??
      (await CapacitorUpdater.download({
        url: manifest.url,
        version: manifest.version,
        checksum: manifest.checksum,
      }));
    await CapacitorUpdater.next({ id: bundle.id });
    pendingUpdate.value = manifest.version;
  } catch (err) {
    console.warn('Update check failed', err?.message || err);
  } finally {
    checking = false;
  }
}

// A bundle may rely on native code added in a later release of the app. The fork's app is numbered after the firmware,
// not like the store app, so its bundles carry a minimum of their own; only the first releases' bundles lack it. A
// version that cannot be read counts as too old: a refused bundle leaves the app working, a wrong one may not.
async function nativeSupports({ minAppVersion, minForkAppVersion }) {
  const { App } = await import('@capacitor/app');
  const { id, version } = await App.getInfo();
  if (id === FORK_APP_ID && minForkAppVersion !== undefined) {
    return (
      FORK_APP_VERSION.test(version) &&
      FORK_APP_VERSION.test(minForkAppVersion) &&
      compareVersions(version, minForkAppVersion) >= 0
    );
  }
  return !minAppVersion || compareVersions(version, minAppVersion) >= 0;
}

function compareVersions(a, b) {
  const pa = String(a).split('.').map(Number);
  const pb = String(b).split('.').map(Number);
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    const diff = (pa[i] || 0) - (pb[i] || 0);
    if (diff !== 0) return diff;
  }
  return 0;
}
