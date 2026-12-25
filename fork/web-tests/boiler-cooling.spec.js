import { test, expect, MODE } from './machine.js';
import { cardWith, expectProfileRestored, started, stopButton, testPumpTool } from './pump-tool.js';

const CARD = 'Run cold water through the steam wand';
const startButton = page => page.getByRole('button', { name: 'Start cooling' });

async function open(page) {
  await page.goto('/settings/calibration');
  await expect(cardWith(page, CARD).getByText('93.0 °C')).toBeVisible();
}

testPumpTool('Cool the boiler', {
  open,
  card: CARD,
  start: 'Start cooling',
  restart: 'Start cooling',
  profileId: 'boiler-cooling',
  stopped: 'Stopped. The machine is in Standby.',
});

test('cools the boiler to 48 °C and stops by itself', async ({ page, machine }) => {
  await open(page);
  await startButton(page).click();
  await started(machine);
  // One low reading does not end the run.
  for (const ct of [70, 48, 60]) machine.report({ ct });
  await expect(cardWith(page, CARD).getByText('60.0 °C')).toBeVisible();
  await expect(stopButton(page)).toBeVisible();
  expect(machine.sent('req:process:deactivate')).toEqual([]);

  for (const ct of [48, 47.5]) machine.report({ ct });
  await expect(page.getByText('Cooled to 48 °C. The machine is in Standby.')).toBeVisible();
  expect(machine.sent('req:process:deactivate')).toHaveLength(1);
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
  // Cool enough now.
  await expect(startButton(page)).toBeDisabled();
});

test('says so when the run ends before the boiler is cool', async ({ page, machine }) => {
  await open(page);
  await startButton(page).click();
  await started(machine);
  machine.finish();
  await expect(page.getByText('Not cool yet after 3 minutes')).toBeVisible();
  await expect(startButton(page)).toBeEnabled();
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
});
