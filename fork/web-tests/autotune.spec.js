import { expect, test } from './machine.js';

const autotuning = waiting => ({
  sys: { s: 'autotuning', m: 'Autotuning...', c: 0, aw: waiting },
});
const ready = {
  sys: { s: 'ready', m: '', c: 0, aw: false },
};

const start = page => page.getByRole('button', { name: 'Start Autotune' });
const cancel = page => page.getByRole('button', { name: 'Cancel', exact: true });
const failed = page => page.getByRole('heading', { name: 'Autotune Failed' });
const waits = page => page.getByText('Autotune starts once the boiler has rested for a minute');

test.beforeEach(({ machine }) => {
  machine.handlers['req:autotune-start'] = () => null;
  machine.handlers['req:change-mode'] = () => null;
});

test('an autotune that waits can be cancelled', async ({ page, machine }) => {
  await page.goto('/settings/calibration');
  await start(page).click();
  machine.report(autotuning(true));
  await expect(waits(page)).toBeVisible();

  await cancel(page).click();
  await expect.poll(() => machine.sent('req:change-mode')).toMatchObject([{ mode: 0 }]);
  machine.send({ tp: 'evt:autotune-failed' });
  machine.report(ready);
  await expect(start(page)).toBeVisible();
  await expect(failed(page)).toBeHidden();
});

test('a page opened while an autotune waits offers the cancel too', async ({ page, machine }) => {
  await page.goto('/settings/calibration');
  await expect(start(page)).toBeVisible();
  machine.report(autotuning(true));
  await expect(cancel(page)).toBeVisible();
});

test('a running autotune has no cancel, and its failure shows', async ({ page, machine }) => {
  await page.goto('/settings/calibration');
  await start(page).click();
  machine.report(autotuning(true));
  await cancel(page).click();
  // It started just before the cancel arrived.
  machine.report(autotuning(false));
  await expect(page.getByText('Autotune in Progress')).toBeVisible();
  await expect(cancel(page)).toBeHidden();

  machine.send({ tp: 'evt:autotune-failed' });
  machine.report(ready);
  await expect(failed(page)).toBeVisible();
});
