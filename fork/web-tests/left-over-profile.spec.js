import { test, expect, MODE } from './machine.js';
import { cardWith, started } from './pump-tool.js';

const TOOL_PROFILE = 'boiler-cooling';
// Longer than the page waits before it calls the profile left over.
const SETTLED_MS = 46_000;
// A recorded run on another device has nothing running for this long while it waits for its shot.
const SHOT_WAIT_MS = 35_000;

const banner = page => page.getByRole('alert').filter({ hasText: "A pump tool's run was cut off" });
const putBack = (page, label) =>
  page.getByRole('button', { name: `Go to Standby and select ${label}` });

async function startCooling(page, machine) {
  await page.clock.install();
  await page.goto('/settings/calibration');
  await expect(cardWith(page, 'Run cold water').getByText('93.0 °C')).toBeVisible();
  await page.getByRole('button', { name: 'Start cooling' }).click();
  await started(machine);
}

// The page dies during the run and is opened again.
async function cutOff(page, machine) {
  await startCooling(page, machine);
  await page.goto('/profiles');
  await expect(page.getByText('Nine bar').first()).toBeVisible();
}

// The page starts its wait at the first report it gets, so one jump of the clock may come too early.
const appears = (page, locator) =>
  expect(async () => {
    await page.clock.fastForward(SETTLED_MS);
    await expect(locator).toBeVisible({ timeout: 500 });
  }).toPass();

test('puts back the profile from before a run whose page died', async ({ page, machine }) => {
  // Not the one the page would pick by itself.
  machine.status.puid = 'nine-bar';
  await cutOff(page, machine);
  // The run goes on without its page.
  await page.clock.fastForward(SETTLED_MS);
  await expect(banner(page)).toBeHidden();

  machine.finish();
  // Real time, for the report to reach the page and for the page to draw what the jump sets off.
  await page.waitForTimeout(300);
  await page.clock.fastForward(SHOT_WAIT_MS);
  await page.waitForTimeout(300);
  await expect(banner(page)).toBeHidden();
  await appears(page, putBack(page, 'Nine bar'));
  await page.goto('/');
  await appears(page, putBack(page, 'Nine bar'));
  expect(machine.status.puid).toBe(TOOL_PROFILE);

  await putBack(page, 'Nine bar').click();
  await expect(banner(page)).toBeHidden();
  await expect.poll(() => machine.profiles.map(p => p.id)).toEqual(['classic', 'nine-bar']);
  expect(machine.status.puid).toBe('nine-bar');
  expect(machine.status.m).toBe(MODE.STANDBY);
});

test('is gone when another profile is picked on the display', async ({ page, machine }) => {
  await cutOff(page, machine);
  machine.finish();
  await appears(page, putBack(page, 'Classic'));
  const { length } = machine.requests;
  machine.report({ p: 'Nine bar', puid: 'nine-bar' });
  await expect(banner(page)).toBeHidden();
  expect(machine.requests).toHaveLength(length);
});

test('offers another profile when the machine refuses the one it named', async ({
  page,
  machine,
}) => {
  await cutOff(page, machine);
  machine.finish();
  await appears(page, putBack(page, 'Classic'));
  machine.profiles = machine.profiles.filter(p => p.id !== 'classic');
  await putBack(page, 'Classic').click();
  await expect(banner(page).getByText('Profile not found')).toBeVisible();
  expect(machine.sent('req:profiles:delete')).toEqual([]);

  await putBack(page, 'Nine bar').click();
  await expect(banner(page)).toBeHidden();
  expect(machine.status.puid).toBe('nine-bar');
});

test('says so when there is no other profile', async ({ page, machine }) => {
  machine.profiles = [{ ...machine.profiles[0], id: TOOL_PROFILE, label: 'Cool', utility: true }];
  machine.status.puid = TOOL_PROFILE;
  await page.clock.install();
  await page.goto('/profiles');
  await appears(page, banner(page).getByText('There is no other profile to brew with.'));
  await expect(banner(page).getByRole('button')).toHaveCount(0);
});

test('does not show during a run of this page', async ({ page, machine }) => {
  // The tool's profile is selected and the run waits for its process.
  machine.handlers['req:process:activate'] = () => null;
  await startCooling(page, machine);
  expect(machine.status.puid).toBe(TOOL_PROFILE);
  await page.clock.fastForward(SETTLED_MS);
  await expect(page.getByRole('button', { name: 'Stop', exact: true })).toBeVisible();
  await expect(banner(page)).toBeHidden();

  // Nor after it: the run puts the profile back itself.
  machine.report();
  await expect.poll(() => machine.status.puid).toBe('classic');
  await page.clock.fastForward(SETTLED_MS);
  await expect(banner(page)).toBeHidden();
});
