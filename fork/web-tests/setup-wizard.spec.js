import { readFileSync } from 'node:fs';
import { test, expect } from './machine.js';

const { id, name, settings } = JSON.parse(
  readFileSync(new URL('../../web/src/data/machineProfiles/gaggia-classic.json', import.meta.url)),
);

const button = (page, label) => page.getByRole('button', { name: label, exact: true });
const next = page => button(page, 'Next');

// A machine that has not been set up shows the wizard on every page.
async function open(page, machine, changes = {}) {
  machine.settings = {
    setupDone: false,
    machineProfileBoard: 'Gaggiuino PCB v3',
    machineProfileCapabilities: { pressure: true, dualBoiler: false },
    ...changes,
  };
  await page.goto('/profiles');
  await expect(page.getByRole('heading', { name: 'Welcome to GaggiMate' })).toBeVisible();
}

const runTest =
  (machine, result) =>
  ({ test: name }) => {
    machine.event({ tp: 'evt:setup:test', test: name, state: 'running', phase: 'heating' });
    setTimeout(() => machine.event({ tp: 'evt:setup:test', test: name, ...result }), 100);
    return { success: true };
  };

test('sets up a machine from its preset', async ({ page, machine }) => {
  await open(page, machine);
  await expect(next(page)).toBeDisabled();
  await page.getByLabel('Configuration Preset').selectOption({ label: name });
  await button(page, 'Apply Preset').click();
  // The question about the values it replaces.
  await button(page, 'Apply Preset').first().click();
  await expect(page.getByText('Machine settings saved')).toBeVisible();
  expect(JSON.parse(machine.settings.machineProfileSelection).id).toBe(id);
  expect(machine.settings.temperatureOffset).toBe(String(settings.temperatureOffset));
  await next(page).click();

  // The pressure test needs a yes first.
  await expect(button(page, 'Start pressure test')).toBeDisabled();
  machine.handlers['req:setup:test:start'] = runTest(machine, {
    state: 'failed',
    reason: 'noRise',
  });
  await button(page, 'Start heating test').click();
  await expect(page.getByText('The temperature did not rise.')).toBeVisible();
  machine.handlers['req:setup:test:start'] = runTest(machine, { state: 'passed' });
  await button(page, 'Run again').click();
  await expect(page.getByText('Test passed')).toBeVisible();
  expect(machine.sent('req:setup:test:start').map(r => r.test)).toEqual(['heater', 'heater']);
  await next(page).click();

  await expect(page.getByText('GaggiMate can connect to your smart home')).toBeVisible();
  await next(page).click();
  await page.getByRole('radio', { name: /^Nine bar/ }).click();
  await expect.poll(() => machine.status.puid).toBe('nine-bar');
  await button(page, 'Start brewing').click();
  await expect(page.getByRole('heading', { name: 'Profiles' })).toBeVisible();
  expect(machine.settingsSaves.at(-1)).toEqual({ setupDone: '1', setupStep: 'done' });
});

test('the pressure test starts after the yes, and can be stopped', async ({ page, machine }) => {
  machine.handlers['req:setup:test:start'] = ({ test: name }) => {
    machine.event({ tp: 'evt:setup:test', test: name, state: 'running', phase: 'building' });
    return { success: true };
  };
  machine.handlers['req:setup:test:abort'] = () => {
    machine.event({ tp: 'evt:setup:test', test: 'pressure', state: 'aborted' });
    return { success: true };
  };
  await open(page, machine, { setupStep: 'tests' });
  await page.getByLabel('I have read this and the machine is ready').check();
  await button(page, 'Start pressure test').click();
  await expect(page.getByText('Building pressure…')).toBeVisible();
  await button(page, 'Stop').click();
  await expect(page.getByText('Test stopped')).toBeVisible();
  expect(machine.sent('req:setup:test:start')).toMatchObject([{ test: 'pressure', ack: true }]);
});

test('the tube fill runs before the tests, and not during one', async ({ page, machine }) => {
  await open(page, machine, { setupStep: 'tests' });
  const start = button(page, 'Start tube fill');
  await expect(start).toBeEnabled();
  machine.event({ tp: 'evt:setup:test', test: 'heater', state: 'running', phase: 'settling' });
  await expect(start).toBeDisabled();
  machine.event({ tp: 'evt:setup:test', test: 'heater', state: 'passed' });
  await expect(start).toBeEnabled();

  // A test that ends while the connection is down is not reported later.
  machine.event({ tp: 'evt:setup:test', test: 'heater', state: 'running', phase: 'settling' });
  await expect(start).toBeDisabled();
  await machine.drop();
  await expect(start).toBeEnabled();
  machine.event({ tp: 'evt:setup:test', test: 'heater', state: 'passed' });
  await expect(button(page, 'Stop')).toBeHidden();

  await start.click();
  await expect.poll(() => machine.status.puid).toBe('tube-fill');
  await expect.poll(() => machine.sent('req:process:activate').length).toBe(1);
  await button(page, 'Stop').click();
  await expect(page.getByText('Stopped. The machine is in Standby.')).toBeVisible();
  await expect.poll(() => machine.status.puid).toBe('classic');
});

test('offers no tube fill without a pressure sensor', async ({ page, machine }) => {
  machine.status.cp = false;
  await open(page, machine, { setupStep: 'tests' });
  await expect(button(page, 'Start heating test')).toBeVisible();
  await expect(button(page, 'Start tube fill')).toBeHidden();
});

test('joins the home network at the end', async ({ page, machine }) => {
  machine.handlers['req:wifi:scan'] = () => {
    const networks = [
      { ssid: 'Home', rssi: -50, secure: true },
      { ssid: 'Open', rssi: -50, secure: false },
    ];
    setTimeout(() => machine.event({ tp: 'evt:wifi:scan', success: true, networks }), 50);
    return { success: true };
  };
  await open(page, machine, { apMode: true, setupStep: 'wifi' });
  await page.getByRole('radio', { name: 'Home' }).check();
  await expect(page.getByText('Open', { exact: true })).toBeHidden();
  await page.getByLabel('Password').fill('short');
  await expect(next(page)).toBeDisabled();
  await page.getByLabel('Password').fill('long enough');
  await next(page).click();
  // Nothing restarts before the last step.
  expect(machine.settingsSaves).toEqual([{ setupStep: 'done' }]);
  await button(page, 'Finish and restart').click();
  await expect(page.getByRole('heading', { name: 'GaggiMate is joining Home' })).toBeVisible();
  expect(machine.settingsSaves.at(-1)).toEqual({
    setupDone: '1',
    setupStep: 'done',
    wifiSsid: 'Home',
    wifiPassword: 'long enough',
    restart: '1',
  });
});

test('can leave the machine for later', async ({ page, machine }) => {
  await open(page, machine);
  await button(page, 'Machine not listed? Continue setup and configure it later.').click();
  await next(page).click();
  await expect(page.getByText('Machine configuration required')).toBeVisible();
  await button(page, 'Start brewing').click();
  await expect(page).toHaveURL('/settings/machine');
  await expect(page.getByLabel('Machine configuration', { exact: true })).toBeVisible();
});

test('can be skipped', async ({ page, machine }) => {
  await open(page, machine);
  await button(page, 'Skip setup').click();
  await expect(page.getByRole('button', { name: 'Start', exact: true })).toBeVisible();
  expect(machine.settingsSaves).toEqual([{ setupDone: '1' }]);
});
