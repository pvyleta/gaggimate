// The phone app's update check (updates.js) against a fake release and fake Capacitor plugins: which web bundles an
// installed app takes, and when it says that it needs a newer app instead.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { registerHooks } from 'node:module';
import test, { beforeEach } from 'node:test';

const FORK_APP = 'eu.gaggimate.mobile.mateuino';
const STORE_APP = 'eu.gaggimate.mobile';

const phone = (globalThis.testPhone = {});
const stubs = {
  './appSettings.js': "export const appSettings = { value: { updateChannel: 'stable' } };",
  '@capacitor/app': 'export const App = { getInfo: async () => globalThis.testPhone.app };',
  '@capacitor/preferences':
    'export const Preferences = { get: async () => ({ value: null }), set: async () => {} };',
  '@capgo/capacitor-updater': `export const CapacitorUpdater = {
    list: async () => ({ bundles: [] }),
    download: async ({ version }) => ({ id: version }),
    next: async ({ id }) => { globalThis.testPhone.taken = id; },
  };`,
};
registerHooks({
  resolve(specifier, context, next) {
    if (Object.hasOwn(stubs, specifier) && context.parentURL?.includes('/src/app/updates.js')) {
      return {
        url: `data:text/javascript,${encodeURIComponent(stubs[specifier])}`,
        shortCircuit: true,
      };
    }
    return next(specifier, context);
  },
  // Vite fills these in at build time.
  load(url, context, next) {
    const loaded = next(url, context);
    if (!url.includes('/src/app/updates.js')) return loaded;
    const source = String(loaded.source)
      .replace('import.meta.env.APP_RELEASE_REPO', "'owner/repo'")
      .replace('import.meta.env.BUNDLE_VERSION', "'running'");
    return { ...loaded, source };
  },
});

const { checkForUpdate, needsNewerApp, pendingUpdate } = await import('../src/app/updates.js');

beforeEach(() => {
  pendingUpdate.value = null;
  needsNewerApp.value = false;
});

async function check(id, version, manifest) {
  phone.app = { id, version };
  phone.taken = null;
  globalThis.fetch = async () => ({
    ok: true,
    json: async () => ({
      version: 'new',
      url: 'https://x/app-web.zip',
      checksum: 'c',
      ...manifest,
    }),
  });
  await checkForUpdate();
}

const assertTaken = message => {
  assert.equal(phone.taken, 'new', message);
  assert.equal(pendingUpdate.value, 'new', message);
  assert.equal(needsNewerApp.value, false, message);
};
const assertRefused = message => {
  assert.equal(phone.taken, null, message);
  assert.equal(pendingUpdate.value, null, message);
  assert.equal(needsNewerApp.value, true, message);
};

const fork = minForkAppVersion => ({ minAppVersion: '1.0.0', minForkAppVersion });

for (const [version, min] of [
  ['1.10.0.2', '1.10.0.3'],
  ['1.10.0.9', '1.10.0.10'],
  ['1.10.0.9', '1.11.0.1'],
  ['1.10.0.0', '1.10.0.1'], // a test build's APK
]) {
  test(`the fork's app ${version} refuses a bundle that needs ${min} and says so`, async () => {
    await check(FORK_APP, version, fork(min));
    assertRefused();
  });
}

for (const [version, min] of [
  ['1.10.0.3', '1.10.0.3'],
  ['1.10.0.10', '1.10.0.9'],
  ['1.11.0.1', '1.10.0.9'],
]) {
  test(`the fork's app ${version} takes a bundle that needs ${min}`, async () => {
    await check(FORK_APP, version, fork(min));
    assertTaken();
  });
}

test("the fork's app takes a bundle of a release from before the field", async () => {
  await check(FORK_APP, '1.10.0.2', { minAppVersion: '1.0.0' });
  assertTaken();
});

test("the fork's app does not compare itself with the store app's minimum when it has its own", async () => {
  await check(FORK_APP, '1.10.0.2', { minAppVersion: '2.0.0', minForkAppVersion: '1.10.0.2' });
  assertTaken();
});

test("the fork's app refuses a minimum or an own version that it cannot read", async () => {
  for (const min of ['', null, '1.0.0', 'v1.10.0-mateuino2', '1.10.0.x', 1]) {
    await check(FORK_APP, '1.10.0.2', fork(min));
    assertRefused(`minimum ${JSON.stringify(min)}`);
  }
  for (const version of ['', undefined, '1.10.0-gca357e2']) {
    await check(FORK_APP, version, fork('1.10.0.0'));
    assertRefused(`version ${JSON.stringify(version)}`);
  }
});

test("the store app ignores the fork's minimum and keeps to its own", async () => {
  await check(STORE_APP, '1.0.0', fork('1.10.0.3'));
  assertTaken();
  pendingUpdate.value = null;
  await check(STORE_APP, '1.0.0', fork('nonsense'));
  assertTaken();
  pendingUpdate.value = null;
  await check(STORE_APP, '1.0.0', { minAppVersion: '1.1.0', minForkAppVersion: '1.10.0.0' });
  assertRefused();
});

test('the message goes when the latest bundle no longer needs a newer app', async () => {
  await check(FORK_APP, '1.10.0.2', fork('1.10.0.3'));
  assertRefused();
  await check(FORK_APP, '1.10.0.2', { ...fork('1.10.0.3'), version: 'running' });
  assert.equal(needsNewerApp.value, false);
  assert.equal(phone.taken, null);
});

test("web/package.json's minimum for the fork's app has the form of its versions", () => {
  const { forkAppMinVersion } = JSON.parse(
    readFileSync(new URL('../package.json', import.meta.url), 'utf8'),
  );
  assert.match(forkAppMinVersion, /^\d+\.\d+\.\d+\.\d+$/);
});
