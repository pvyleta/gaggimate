import { test, expect, MODE } from './machine.js';
import { SHOT, expectProfileRestored, stopButton, testPumpTool } from './pump-tool.js';
import { shotFile } from './shot-files.js';

const button = (page, name) => page.getByRole('button', { name, exact: true });
const next = page => button(page, 'Next');
const weight = page => page.getByLabel('Weight in the cup (g)');

const FLOW = { 1: 8, 9: 4 };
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
  const readings = setInterval(() => machine.report({ pr: pressure, fl: 2.6 }), 500);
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
  card: 'Kitchen scale',
  start: 'Start run',
  restart: 'Start run',
  profileId: 'pump-flow-calibration-setup',
  stopped: 'Set-up stopped before the pressure and flow held steady. Repeat it.',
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
      await expect(next(page)).toBeDisabled();
      await button(page, 'Start run').click();
      await running(machine);
      machine.finish();
      machine.saveShot(run(pressure, seconds));
      await weight(page).fill(grams);
      await next(page).click();
    }
    await expect(page.getByRole('heading', { name: `${pressure} bar · Result` })).toBeVisible();
    await button(page, pressure === 1 ? 'Next: 9 bar' : 'Show coefficients').click();
  }

  await expect(page.getByText('11.000,4.500', { exact: true })).toBeVisible();
  await expect.poll(() => machine.notes.size).toBe(4);
  expect(machine.notes.get(1).notes).toMatch(
    /^Pump calibration: 1 bar, 30 s, 300 g weighed, .* ml estimated, coefficients 10,5$/,
  );
  expect(machine.sent('req:process:deactivate')).toHaveLength(2); // the two set-ups
  expect(machine.status.m).toBe(MODE.STANDBY);
  await expectProfileRestored(machine);
  expect(machine.settingsSaves).toEqual([]);

  await button(page, 'Save to machine').click();
  await expect(page.getByText('Coefficients saved to machine: 11.000,4.500')).toBeVisible();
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
  await expect(next(page)).toBeDisabled();

  await button(page, 'Start run').click();
  await running(machine);
  machine.report({ process: SHOT });
  machine.saveShot(run(1, 30));
  await expect(page.getByText('Run not recorded')).toBeVisible();
  await expect(weight(page)).toBeHidden();
  await expect(next(page)).toBeDisabled();
});

test('the set-up shows the flow, says which way to turn and goes on by itself once both hold', async ({
  page,
  machine,
}) => {
  await open(page);
  await button(page, 'Start run').click();
  await running(machine);
  machine.report({ pr: 1, fl: 1.7 });
  await expect(page.getByText('1.7 ml/s')).toBeVisible();
  await expect(page.getByText('Open the valve a little')).toBeVisible();

  const readings = setInterval(() => machine.report({ pr: 1, fl: 2.6 }), 500);
  try {
    await expect(page.getByText('Good, leave the valve there')).toBeVisible();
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

test('refuses a measuring run below 2 ml/s and offers the set-up again', async ({
  page,
  machine,
}) => {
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
  await expect(page.getByRole('alert')).toContainText('The flow averaged 1.7 ml/s');
  await expect(weight(page)).toBeHidden();
  await expect(next(page)).toBeDisabled();
  // One click starts it.
  await button(page, 'Repeat set-up').click();
  await expect(page.getByRole('heading', { name: '1 bar · Set the steam valve' })).toBeVisible();
  await running(machine);
});
