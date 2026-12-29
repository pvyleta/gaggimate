import { test, expect } from './machine.js';

const HOT = { h: 2, max: 98, s: 840, o: true, c: 1, cs: -1, cr: 0 };
const NORMAL = { h: 0, max: 98, s: 0, o: false, c: 0, cs: -1, cr: 0 };
const start = page => page.getByRole('button', { name: 'Start', exact: true });

test('a boiler above the limit takes the start button away and offers cooling', async ({
  page,
  machine,
}) => {
  await page.goto('/');
  await expect(start(page)).toBeVisible();
  machine.report({ ct: 156.4, bg: HOT });
  await expect(
    page.getByText('Too hot to brew: 157 °C. Wait for 98 °C, about 14 min.'),
  ).toBeVisible();
  await expect(start(page)).toBeHidden();

  machine.handlers['req:cool:start'] = () => null;
  await page.getByRole('button', { name: 'Cool the boiler' }).click();
  await expect(page.getByRole('dialog')).toContainText('Boiler 157 °C, stops at 93 °C.');
  expect(machine.sent('req:cool:start')).toHaveLength(0);
  await page.getByRole('button', { name: 'Start cooling' }).click();
  await expect.poll(() => machine.sent('req:cool:start').length).toBe(1);
});

test('cooling is offered while the hold of a boost that Steam cut short still stands', async ({
  page,
  machine,
}) => {
  await page.goto('/');
  await expect(start(page)).toBeVisible();
  machine.report({ ct: 140, bg: HOT, gwh: true });
  await expect(page.getByText('Too hot to brew: 140 °C.')).toBeVisible();
  await expect(page.getByText('Boost warm-up.')).toBeHidden();
  machine.handlers['req:cool:start'] = () => null;
  await page.getByRole('button', { name: 'Cool the boiler' }).click();
  await page.getByRole('button', { name: 'Start cooling' }).click();
  await expect.poll(() => machine.sent('req:cool:start').length).toBe(1);
});

test('a boost can hold flushes only, and on older firmware holds both', async ({
  page,
  machine,
}) => {
  await page.goto('/');
  const flush = page.getByRole('button', { name: 'Flush water' });
  await expect(flush).toBeVisible();
  machine.report({ gwh: true });
  await expect(start(page)).toBeHidden();
  await expect(flush).toBeHidden();
  // A cool profile is selected.
  machine.report({ gwh: false, gwf: true });
  await expect(start(page)).toBeVisible();
  await expect(flush).toBeHidden();
  machine.report({ gwf: false });
  await expect(flush).toBeVisible();
  // The firmware is replaced by an older one while the page is open.
  delete machine.status.gwf;
  machine.report({ gwh: true });
  await expect(flush).toBeHidden();
});

test('while it cools the dashboard counts down, stops on a press and says how it ended', async ({
  page,
  machine,
}) => {
  await page.goto('/');
  await expect(start(page)).toBeVisible();
  machine.report({
    ct: 120,
    bg: { ...HOT, c: 2, cs: 9 },
    process: { a: 1, u: 1, s: 'brew', l: 'Cool', e: 5000, tt: 'time', pt: 62000, pp: 5000 },
  });
  await expect(page.getByText('Cooling: 120 °C, about 9 s left')).toBeVisible();
  await expect(page.getByText('Cooling the boiler')).toBeVisible();
  machine.handlers['req:process:deactivate'] = () => null;
  await page.getByRole('button', { name: 'Pause' }).click();
  await expect.poll(() => machine.sent('req:process:deactivate').length).toBe(1);

  machine.report({ ct: 93, bg: { ...NORMAL, cr: 1 }, process: null });
  await expect(page.getByText('Cooled. Close the wand.')).toBeVisible();
  await expect(start(page)).toBeVisible();
  await page.getByRole('button', { name: 'OK' }).click();
  await expect(page.getByText('Cooled. Close the wand.')).toBeHidden();
});

test('off the target the question names both temperatures, once', async ({ page, machine }) => {
  await page.goto('/');
  await expect(start(page)).toBeVisible();
  // The group still warms as well: its own question stays away.
  machine.report({ ct: 96, bg: { ...NORMAL, o: true }, gwg: 1, gwh: false });
  machine.handlers['req:process:activate'] = () => null;
  await start(page).click();
  await expect.poll(() => machine.sent('req:process:activate').length).toBe(1);
  machine.event({ tp: 'evt:brew:confirm', warn: [{ k: 'temperature', l: 1 }] });
  const dialog = page.getByRole('dialog');
  await expect(dialog).toContainText('Boiler 96 °C, target 93 °C.');
  await expect(dialog).not.toContainText('Temperature not stable');
  await page.getByRole('button', { name: 'Start anyway' }).click();
  await expect.poll(() => machine.sent('req:process:activate').at(-1).ignoreWarnings).toBe(true);
});
