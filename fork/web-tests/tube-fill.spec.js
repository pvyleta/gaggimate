import { test, expect, MODE } from './machine.js';
import { cardWith, expectProfileRestored, started, stopButton, testPumpTool } from './pump-tool.js';

const CARD = 'Removes air from the tube of a pressure sensor';
const startButton = page => page.getByRole('button', { name: 'Start tube fill' });

async function open(page) {
  await page.goto('/settings/calibration');
  await expect(startButton(page)).toBeEnabled();
}

testPumpTool('Tube fill', {
  open,
  card: CARD,
  start: 'Start tube fill',
  restart: 'Start tube fill',
  profileId: 'tube-fill',
  stopped: 'Stopped. The machine is in Standby.',
  fromSteam: true,
});

for (const [what, seconds, text] of [
  ['fills the tube and ends in Standby', 90, 'Tube filled. The machine is in Standby.'],
  ['says so when it is stopped at the machine', 30, 'The run ended early.'],
]) {
  test(what, async ({ page, machine }) => {
    await page.clock.install();
    await open(page);
    await startButton(page).click();
    await started(machine);
    await page.clock.fastForward(seconds * 1000);
    machine.report();
    machine.finish();
    await expect(cardWith(page, CARD).getByText(text)).toBeVisible();
    expect(machine.status.m).toBe(MODE.STANDBY);
    await expectProfileRestored(machine);
  });
}

test('does not claim a fill whose end it did not see', async ({ page, machine }) => {
  await page.clock.install();
  await open(page);
  await startButton(page).click();
  await started(machine);
  await page.clock.fastForward(90 * 1000);
  machine.finish();
  await expect(cardWith(page, CARD).getByText('The run ended. The machine is in')).toBeVisible();
});

test('only one tool runs at a time', async ({ page, machine }) => {
  await open(page);
  const cool = page.getByRole('button', { name: 'Start cooling' });
  await startButton(page).click();
  await expect(cool).toBeDisabled();
  await started(machine);
  await stopButton(page).click();
  await expectProfileRestored(machine);
  await expect(cool).toBeEnabled();
});

test('does not start above 98 °C', async ({ page, machine }) => {
  await open(page);
  machine.report({ ct: 99 });
  await expect(cardWith(page, CARD).getByText('The boiler is above 98 °C.')).toBeVisible();
  await expect(startButton(page)).toBeDisabled();
  machine.report({ ct: 98 });
  await expect(startButton(page)).toBeEnabled();
});

for (const [from, status, modes = [MODE.BREW, MODE.STANDBY]] of [
  ['Standby', { m: MODE.STANDBY }],
  ['Water', { m: MODE.WATER }],
  ['the boost warm-up', { m: MODE.BREW, ct: 60, gwh: true }],
  // By way of Standby: straight to Brew, the module would run its boiler fill first.
  ['Steam', { m: MODE.STEAM, process: { a: 1 } }, [MODE.STANDBY, MODE.BREW, MODE.STANDBY]],
]) {
  test(`starts from ${from} and ends in Standby`, async ({ page, machine }) => {
    await page.clock.install();
    // As the module does: the boost holds no run with the tube fill's target.
    const select = machine.handlers['req:profiles:select'];
    machine.handlers['req:profiles:select'] = r => {
      if (r.id === 'tube-fill') machine.report({ gwh: false });
      return select(r);
    };
    await open(page);
    machine.report(status);
    await startButton(page).click();
    await started(machine);
    await page.clock.fastForward(90 * 1000);
    machine.report();
    machine.finish();
    await expect(cardWith(page, CARD).getByText('Tube filled.')).toBeVisible();
    expect(machine.sent('req:change-mode').map(r => r.mode)).toEqual(modes);
    expect(machine.status.m).toBe(MODE.STANDBY);
    await expectProfileRestored(machine);
  });
}
