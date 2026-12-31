import { test, expect, MODE } from './machine.js';
import { SHOT, expectProfileRestored, stopButton, testPumpTool } from './pump-tool.js';
import { shotFile } from './shot-files.js';

const button = (page, name) => page.getByRole('button', { name, exact: true });
const next = page => button(page, 'Next');
const weight = page => page.getByLabel('Water in the jug (g)');

const FLOW = { 1: 8, 9: 4 };
const SETUP_FLOW = { 1: 3, 9: 2 }; // the least that the set-up accepts
const run = (pressure, seconds) =>
  shotFile([
    {
      name: `Build ${pressure} bar`,
      seconds: 5,
      pressure,
      flow: FLOW[pressure],
    },
    {
      name: `Measure ${pressure} bar`,
      seconds,
      pressure,
      flow: FLOW[pressure],
    },
  ]);

async function open(page) {
  await page.goto('/settings/calibration');
  await page.getByRole('button', { name: 'Kitchen scale' }).click();
  await button(page, 'Start calibration').click();
  await expect(page.getByRole('heading', { name: '1 bar · Set the steam valve' })).toBeVisible();
}

// The set-up cannot be skipped: it ends once the pressure and enough flow have held for 5 s.
async function setUp(page, machine, pressure, click = 'Start run') {
  await expect(next(page)).toBeHidden();
  await button(page, click).click();
  await running(machine);
  const readings = setInterval(
    () => machine.report({ pr: pressure, fl: SETUP_FLOW[pressure] }),
    500,
  );
  try {
    await expect(page.getByRole('heading', { name: `${pressure} bar · 30 s run` })).toBeVisible({
      timeout: 15_000,
    });
  } finally {
    clearInterval(readings);
  }
}

const running = machine => expect.poll(() => machine.status.process?.a).toBe(1);

test.beforeEach(({ machine }) => {
  machine.settings.pumpModelCoeffs = '10,5';
});

testPumpTool('pump calibration with a kitchen scale', {
  open,
  // The mode buttons leave once the wizard is open; the other mode's text stays, hidden.
  card: 'Place a scale with a cup',
  start: 'Start run',
  restart: 'Start run',
  profileId: 'pump-flow-calibration-setup',
  stopped: 'Set-up stopped. Start it again.',
});

test('measures both pressures with typed weights and saves the new coefficients', async ({
  page,
  machine,
}) => {
  await open(page);
  // The cup holds 10 % more than the machine estimates between the two runs at 1 bar, and 10 % less at 9 bar.
  for (const [pressure, short, long] of [
    [1, '300', '564'],
    [9, '130,5', '238,5'],
  ]) {
    await expect(
      page.getByRole('heading', {
        name: `${pressure} bar · Set the steam valve`,
      }),
    ).toBeVisible();
    await setUp(page, machine, pressure);
    for (const [seconds, grams] of [
      [30, short],
      [60, long],
    ]) {
      await expect(
        page.getByRole('heading', {
          name: `${pressure} bar · ${seconds} s run`,
        }),
      ).toBeVisible();
      await expect(next(page)).toBeHidden();
      await button(page, 'Start run').click();
      await running(machine);
      machine.finish();
      machine.saveShot(run(pressure, seconds));
      await expect(next(page)).toBeDisabled();
      await expect(weight(page)).toBeFocused();
      await page.keyboard.type(grams);
      await page.keyboard.press('Enter');
    }
  }

  await expect(page.getByRole('row', { name: '1 bar 10 11 (+10 %)' })).toBeVisible();
  await expect(page.getByRole('row', { name: '9 bar 5 4.5 (−10 %)' })).toBeVisible();
  await expect.poll(() => machine.notes.size).toBe(4);
  expect(machine.notes.get(1).notes).toMatch(
    /^Pump calibration: 1 bar, 30 s, 300 g weighed, .* ml estimated, coefficients 10,5$/,
  );
  expect(machine.sent('req:process:deactivate')).toHaveLength(2); // the two set-ups
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
  expect(machine.settingsSaves).toEqual([]);

  await button(page, 'Save to machine').click();
  await expect(page.getByText('Saved to machine.')).toBeVisible();
  expect(machine.settingsSaves).toEqual([{ pumpModelCoeffs: '11.000,4.500' }]);
});

test('takes no weight for a measuring run that was stopped or that another process followed', async ({
  page,
  machine,
}) => {
  await open(page);
  await setUp(page, machine, 1);
  await button(page, 'Start run').click();
  await running(machine);
  await stopButton(page).click();
  await expect(page.getByText('Run stopped; repeat it to get a weight.')).toBeVisible();
  await expect(weight(page)).toBeHidden();
  await expect(next(page)).toBeHidden();

  await button(page, 'Start run').click();
  await running(machine);
  machine.report({ process: SHOT });
  machine.saveShot(run(1, 30));
  await expect(page.getByText('Run not recorded')).toBeVisible();
  await expect(weight(page)).toBeHidden();
  await expect(next(page)).toBeHidden();
});

test('the set-up shows the flow, says which way to turn and goes on by itself once both hold', async ({
  page,
  machine,
}) => {
  await open(page);
  await button(page, 'Start run').click();
  await running(machine);
  machine.report({ pr: 1, fl: 2.7 });
  await expect(page.getByText('2.7 ml/s')).toBeVisible();
  await expect(page.getByText('Open the valve a little')).toBeVisible();

  const readings = setInterval(() => machine.report({ pr: 1, fl: 3 }), 500);
  try {
    await expect(page.getByText('Good, leave it there')).toBeVisible();
    await expect(page.locator('.bg-success', { hasText: 'ml/s' })).toBeVisible();
    await expect(page.getByRole('heading', { name: '1 bar · 30 s run' })).toBeVisible({
      timeout: 15_000,
    });
  } finally {
    clearInterval(readings);
  }
  expect(machine.sent('req:process:deactivate')).toHaveLength(1);
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
});

test('a measuring run takes less flow than the set-up asked for', async ({ page, machine }) => {
  await open(page);
  await setUp(page, machine, 1);
  await button(page, 'Start run').click();
  await running(machine);
  machine.finish();
  machine.saveShot(
    shotFile([
      { name: 'Build 1 bar', seconds: 5, pressure: 1, flow: 1.7 },
      { name: 'Measure 1 bar', seconds: 30, pressure: 1, flow: 1.7 },
    ]),
  );
  await expect(weight(page)).toBeFocused();
  await expect(page.getByRole('alert')).toBeHidden();
});

test('the measuring time stays on one line on a phone', async ({ page, machine }) => {
  await page.setViewportSize({ width: 360, height: 780 });
  await open(page);
  await setUp(page, machine, 1);
  await button(page, 'Start run').click();
  await running(machine);
  machine.report({
    process: { ...machine.status.process, l: 'Measure 1 bar', pp: 28_000 },
  });
  const time = page.getByText('Measuring: 28 of 30 s');
  await expect(time).toBeVisible();
  const lines = await time.evaluate(
    el => el.getBoundingClientRect().height / parseFloat(getComputedStyle(el).lineHeight),
  );
  expect(lines).toBeLessThan(1.5);
});

test('a mistyped weight is corrected on the way back, without a new run', async ({
  page,
  machine,
}) => {
  await open(page);
  await expect(page.getByText('Step 1 of 6')).toBeVisible();
  await setUp(page, machine, 1);
  const measure = async seconds => {
    await button(page, 'Start run').click();
    await running(machine);
    machine.finish();
    machine.saveShot(run(1, seconds));
  };
  await measure(30);
  await weight(page).fill('30x');
  await expect(page.getByText('Enter the grams as a number.')).toBeVisible();
  await expect(next(page)).toBeDisabled();
  await weight(page).fill('3000');
  await next(page).click();
  await expect(page.getByRole('alert')).toContainText(
    'Check the weight: the machine estimates 278',
  );
  // Near enough to the estimate to show only against the next run.
  await weight(page).fill('550');
  await next(page).click();
  await measure(60);
  await weight(page).fill('540');
  await next(page).click();
  await expect(page.getByRole('alert')).toContainText('The 60 s run must weigh more');
  await button(page, 'Back').click();
  await expect(weight(page)).toHaveValue('550');
  await weight(page).fill('300');
  await next(page).click();
  await expect(weight(page)).toHaveValue('540');
  await next(page).click();
  await expect(page.getByRole('heading', { name: '9 bar · Set the steam valve' })).toBeVisible();
  await expect(page.getByText('Step 4 of 6')).toBeVisible();
  await expect.poll(() => machine.notes.get(1).notes).toContain(' 300 g weighed');
});

test('a refused save says why and can be tried again', async ({ page, machine }) => {
  await open(page);
  for (const [pressure, short, long] of [
    [1, '300', '564'],
    [9, '130', '238'],
  ]) {
    await setUp(page, machine, pressure);
    for (const [seconds, grams] of [
      [30, short],
      [60, long],
    ]) {
      await button(page, 'Start run').click();
      await running(machine);
      machine.finish();
      machine.saveShot(run(pressure, seconds));
      await weight(page).fill(grams);
      await next(page).click();
    }
  }
  let answerSave;
  const saveAnswered = new Promise(resolve => (answerSave = resolve));
  await page.route(
    '**/api/settings',
    async route => {
      await saveAnswered;
      await route.fulfill({ status: 500 });
    },
    { times: 1 },
  );
  await button(page, 'Save to machine').click();
  // The save under way is of the weights shown.
  await expect(button(page, 'Back')).toBeDisabled();
  await expect(button(page, 'Cancel')).toBeDisabled();
  answerSave();
  await expect(page.getByRole('alert')).toContainText('Save failed');
  await button(page, 'Save to machine').click();
  await expect(page.getByText('Saved to machine.')).toBeVisible();
  await expect(page.getByRole('alert')).toBeHidden();
});

test('Repeat run goes back to the start of its step, and Cancel asks first', async ({
  page,
  machine,
}) => {
  await open(page);
  await expect(page.getByRole('button', { name: 'Bluetooth scale' })).toBeHidden();
  await setUp(page, machine, 1);
  await button(page, 'Start run').click();
  await running(machine);
  machine.finish();
  machine.saveShot(run(1, 30));
  await expect(weight(page)).toBeVisible();
  const starts = machine.sent('req:process:activate').length;
  await button(page, 'Repeat run').click();
  await expect(page.getByText('Empty and tare the jug')).toBeVisible();
  await expect(button(page, 'Start run')).toBeEnabled();
  expect(machine.sent('req:process:activate')).toHaveLength(starts);

  await button(page, 'Cancel').click();
  await expect(page.getByRole('heading', { name: '1 bar · 30 s run' })).toBeVisible();
  await button(page, 'Discard the calibration?').click();
  await expect(button(page, 'Start calibration')).toBeVisible();
  await expect(page.getByRole('button', { name: 'Bluetooth scale' })).toBeVisible();
});
