import { test, expect, MODE } from './machine.js';
import { expectProfileRestored, started, testPumpTool } from './pump-tool.js';
import { shotFile } from './shot-files.js';

// The scale sees 10 % more than the machine estimates at 1 bar, and 10 % less at 9 bar.
const RUN = shotFile([
  { name: 'Build 1 bar', seconds: 3, pressure: 1, flow: 8 },
  { name: 'Measure 1 bar', seconds: 10, pressure: 1, flow: 8, weightFlow: 8.8, temperature: 25 },
  { name: 'Build 9 bar', seconds: 3, pressure: 9, flow: 4 },
  { name: 'Measure 9 bar', seconds: 10, pressure: 9, flow: 4, weightFlow: 3.6, temperature: 25 },
]);

// The kitchen-scale calibration has the same line, hidden.
const currentCoefficients = (page, value) =>
  page.getByText(`Current coefficients: ${value}`).filter({ visible: true });
const startButton = page => page.getByRole('button', { name: 'Start calibration' });

async function open(page) {
  await page.goto('/settings/calibration');
  await page.getByRole('button', { name: 'Bluetooth scale' }).click();
}

test.beforeEach(({ machine }) => {
  machine.settings.pumpModelCoeffs = '10,5';
});

testPumpTool('pump calibration with a Bluetooth scale', {
  open,
  card: 'Kitchen scale',
  start: 'Start calibration',
  restart: 'Retry',
  profileId: 'pump-flow-calibration',
  stopped: 'Error: Calibration cancelled.',
  shot: RUN,
});

test('measures both pressures in one run and saves the new coefficients', async ({
  page,
  machine,
}) => {
  await open(page);
  await expect(currentCoefficients(page, '10,5')).toBeVisible();
  // Changed from another tab: the machine measures with these, not with the ones the page loaded.
  machine.settings.pumpModelCoeffs = '20,10';
  await startButton(page).click();
  await started(machine);
  machine.finish();
  machine.saveShot(RUN);

  await expect(page.getByText('22.000,9.000', { exact: true })).toBeVisible();
  await expect(page.getByText('20,10', { exact: true })).toBeVisible();
  expect(machine.sent('req:process:deactivate')).toEqual([]);
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
  expect(machine.settingsSaves).toEqual([]);

  await page.getByRole('button', { name: 'Save to machine' }).click();
  await expect(page.getByText('Coefficients saved to machine: 22.000,9.000')).toBeVisible();
  expect(machine.settingsSaves).toEqual([{ pumpModelCoeffs: '22.000,9.000' }]);
  await page.getByRole('button', { name: 'Done' }).click();
  await expect(currentCoefficients(page, '22.000,9.000')).toBeVisible();
});

test('refuses a polynomial pump model before the run', async ({ page, machine }) => {
  machine.settings.pumpModelCoeffs = '0,0,-0.5,10';
  await open(page);
  await startButton(page).click();
  await expect(
    page.getByText('The current coefficients "0,0,-0.5,10" are a polynomial model.'),
  ).toBeVisible();
  expect(machine.sent('req:profiles:save')).toEqual([]);
  expect(machine.sent('req:process:activate')).toEqual([]);
});

test('measures a run that ended while the connection was down', async ({ page, machine }) => {
  await open(page);
  await startButton(page).click();
  await started(machine);
  await machine.disconnect();
  machine.finish();
  machine.saveShot(RUN);
  machine.reconnect();

  await expect(page.getByText('11.000,4.500', { exact: true })).toBeVisible();
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
});
