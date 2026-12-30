import { test, expect, MODE } from './machine.js';

const button = (page, name) => page.getByRole('button', { name, exact: true });

test('starts and stops a shot', async ({ page, machine }) => {
  await page.goto('/');
  await button(page, 'Start').click();
  await expect(page.getByText('Now Brewing · Classic')).toBeVisible();
  await expect(page.getByText('Preinfusion')).toBeVisible();
  machine.enterPhase(1);
  await expect(page.getByText('Infusion', { exact: true })).toBeVisible();
  expect(machine.sent('req:process:activate')).toHaveLength(1);

  await button(page, 'Pause').click();
  await expect(button(page, 'Start')).toBeVisible();
  expect(machine.sent('req:process:deactivate')).toHaveLength(1);
});

test('shows a finished shot until it is confirmed', async ({ page, machine }) => {
  await page.goto('/');
  await button(page, 'Start').click();
  // The page drops the last shot's numbers just after the start. The second phase comes after that.
  machine.enterPhase(1);
  await expect(page.getByText('Infusion', { exact: true })).toBeVisible();
  machine.event({ tp: 'evt:shot-finished-stats', maxPressure: 9.1, avgFlow: 2.25 });
  machine.report({ process: { a: 0, s: 'brew', l: 'Pull', e: 31_000 }, cw: 36.4 });
  await expect(page.getByText('Finished · Classic')).toBeVisible();
  for (const text of ['0:31', '36.4g', '9.1 bar', '2.25 ml/s'])
    await expect(page.getByText(text, { exact: true }).first()).toBeVisible();

  await button(page, 'Finish').click();
  await expect(button(page, 'Start')).toBeVisible();
  expect(machine.sent('req:process:clear')).toHaveLength(1);
  expect(machine.sent('req:process:activate')).toHaveLength(1);
});

test('asks before a shot with a warning, and Back does not start it', async ({ page, machine }) => {
  machine.handlers['req:brew:confirm:cancel'] = () => null;
  machine.handlers['req:process:activate'] = ({ ignoreWarnings }) => {
    if (ignoreWarnings) machine.enterPhase(0);
    else machine.event({ tp: 'evt:brew:confirm', warn: [{ k: 'temperature', l: 1 }] });
    return null;
  };
  const question = page.getByRole('dialog', { name: 'Start brew anyway?' });
  await page.goto('/');
  await button(page, 'Start').click();
  await expect(question.getByRole('listitem')).toHaveCount(1);
  await question.getByRole('button', { name: 'Back' }).click();
  await expect(question).toBeHidden();
  await expect.poll(() => machine.sent('req:brew:confirm:cancel').length).toBe(1);
  await expect(button(page, 'Start')).toBeVisible();

  await button(page, 'Start').click();
  await question.getByRole('button', { name: 'Start anyway' }).click();
  await expect(button(page, 'Pause')).toBeVisible();
  await expect(question).toBeHidden();
  expect(machine.sent('req:process:activate').map(r => r.ignoreWarnings)).toEqual([
    undefined,
    undefined,
    true,
  ]);
});

test('the question closes when it is answered on the display', async ({ page, machine }) => {
  const question = page.getByRole('dialog', { name: 'Start brew anyway?' });
  await page.goto('/');
  await expect(button(page, 'Start')).toBeVisible();
  machine.event({ tp: 'evt:brew:confirm', warn: [{ k: 'temperature', l: 1 }] });
  await expect(question).toBeVisible();
  machine.event({ tp: 'evt:brew:confirm:cancel' });
  await expect(question).toBeHidden();
  expect(machine.sent('req:process:activate')).toEqual([]);
});

test('changes the mode', async ({ page, machine }) => {
  await page.goto('/');
  await button(page, 'Steam').click();
  await expect(button(page, 'Steam')).toHaveAttribute('aria-pressed', 'true');
  await expect(button(page, 'Start')).toBeHidden();

  await button(page, 'Standby').click();
  await expect(page.getByText('Machine is ready, wake up to use')).toBeVisible();
  await expect(button(page, 'Start')).toBeHidden();

  await button(page, 'Brew').click();
  await expect(button(page, 'Start')).toBeVisible();
  expect(machine.sent('req:change-mode').map(r => r.mode)).toEqual([
    MODE.STEAM,
    MODE.STANDBY,
    MODE.BREW,
  ]);
});

test('takes the controls away while there is no connection', async ({ page, machine }) => {
  await page.goto('/');
  await expect(button(page, 'Start')).toBeVisible();
  await machine.disconnect();
  await expect(page.getByText('Connecting to the machine...')).toBeVisible();
  await expect(button(page, 'Start')).toBeHidden();
  await expect(button(page, 'Steam')).toBeDisabled();

  machine.reconnect();
  await expect(button(page, 'Start')).toBeVisible();
  await expect(button(page, 'Steam')).toBeEnabled();
});

test('takes the controls away while the controller reports an error', async ({ page, machine }) => {
  await page.goto('/');
  await expect(button(page, 'Start')).toBeVisible();
  machine.report({ sys: { s: 'error', m: 'Temperature sensor failed', c: 4 } });
  await expect(page.getByText('Temperature sensor failed')).toBeVisible();
  await expect(button(page, 'Start')).toBeHidden();
  await expect(button(page, 'Brew')).toBeDisabled();
});

test('flushes while the button is held', async ({ page, machine }) => {
  machine.handlers['req:flush:start'] = () => {
    machine.report({ process: { a: 1, u: 1, s: 'brew', l: 'Flush' } });
    return { success: true };
  };
  machine.handlers['req:flush:stop'] = () => {
    machine.report({ process: { a: 0, u: 1, s: 'brew', l: 'Flush', e: 2000 } });
    return { success: true };
  };
  await page.goto('/');
  const flush = button(page, 'Flush water');
  await flush.hover();
  await page.mouse.down();
  await expect(flush).toHaveAttribute('aria-pressed', 'true');
  expect(machine.sent('req:flush:stop')).toEqual([]);

  // Released beside the button.
  await page.mouse.move(5, 5);
  await page.mouse.up();
  await expect(flush).toHaveAttribute('aria-pressed', 'false');
  await expect(button(page, 'Start')).toBeVisible();
  expect(machine.sent('req:flush:start')).toHaveLength(1);
  expect(machine.sent('req:flush:stop')).toHaveLength(1);
  // Nobody has to confirm a flush.
  expect(machine.sent('req:process:clear').length).toBeGreaterThan(0);
});

test('selects a favorite profile', async ({ page, machine }) => {
  // The panel is not on the dashboard until the user puts it there.
  await page.addInitScript(() =>
    localStorage.setItem(
      'dashboardPanels',
      JSON.stringify(['mode', 'profile', 'favorites', 'metrics', 'action']),
    ),
  );
  await page.goto('/');
  await page.getByRole('button', { name: /^Nine bar/ }).click();
  await expect.poll(() => machine.status.puid).toBe('nine-bar');
  await button(page, 'Start').click();
  await expect(page.getByText('Now Brewing · Nine bar')).toBeVisible();
});

test('shows recent shots in the 24-hour format after a page load', async ({ page, machine }) => {
  // The card with the times needs a window 700 px high, more than the phone's.
  await page.setViewportSize({ width: 1280, height: 800 });
  await page.addInitScript(() => localStorage.setItem('dashboardShowRecentShots', 'true'));
  machine.saveShot(Buffer.alloc(0), { profile: 'Classic' });
  machine.settings.clock24hFormat = true;
  await page.goto('/');
  // The page holds the date twice, for narrow and wide screens.
  const date = page.getByText(/2026, \d\d:\d\d/).filter({ visible: true });
  await expect(date).toHaveText(/\d\d:\d\d$/);
});
