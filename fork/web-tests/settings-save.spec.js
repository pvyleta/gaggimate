import { test, expect } from './machine.js';

test('the Dashboard Layout select keeps its value after a save', async ({ page, machine }) => {
  await page.addInitScript(() => localStorage.setItem('dashboardLayout', 'order-last'));
  await page.goto('/settings/general');
  const layout = page.getByLabel('Dashboard Layout');
  await expect(layout).toHaveValue('order-last');
  const save = page.getByRole('button', { name: 'Save Settings' });
  await save.click();
  await expect.poll(() => machine.settingsSaves.length).toBe(1);
  // Disabled until the page has taken over the machine's answer.
  await expect(save).toBeEnabled();
  await expect(layout).toHaveValue('order-last');
});

test('a value typed while a save is out stays, and the next save sends it', async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, { standbyTimeout: 900, mainBrightness: 16 });
  let answer;
  const held = new Promise(resolve => (answer = resolve));
  await page.route('**/api/settings', async route => {
    if (route.request().method() === 'POST') await held;
    return route.fallback();
  });
  await page.goto('/settings/general');
  const timeout = page.locator('#standbyTimeout');
  const brightness = page.locator('#mainBrightness');
  const save = page.getByRole('button', { name: 'Save Settings' });
  await timeout.fill('600');
  await save.click();
  await expect(save).toBeDisabled();
  await brightness.fill('8');
  answer();
  await expect(save).toBeEnabled();
  await expect(timeout).toHaveValue('600');
  await expect(brightness).toHaveValue('8');
  await save.click();
  await expect
    .poll(() => machine.settingsSaves)
    .toEqual([{ standbyTimeout: '600' }, { mainBrightness: '8' }]);
});

test('an imported value is still sent by the next save when the first one fails', async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, { standbyTimeout: 900 });
  let failures = 1;
  await page.route('**/api/settings', route =>
    route.request().method() === 'POST' && failures-- > 0
      ? route.fulfill({ status: 500 })
      : route.fallback(),
  );
  await page.goto('/settings/general');
  await expect(page.locator('#standbyTimeout')).toHaveValue('900');
  await page.locator('#settingsImport').setInputFiles({
    name: 'settings.json',
    mimeType: 'application/json',
    buffer: Buffer.from('{"standbyTimeout": 900}'),
  });
  const save = page.locator('form').getByRole('button', { name: 'Save Settings' });
  const failed = page.waitForEvent('dialog').then(dialog => dialog.dismiss());
  await save.click();
  await failed;
  await expect(save).toBeEnabled();
  await save.click();
  await expect.poll(() => machine.settingsSaves).toEqual([{ standbyTimeout: '900' }]);
});

const autotune = (machine, pid) => {
  machine.settings.pid = pid;
  machine.event({ tp: 'evt:autotune-result', pid });
};

// The Machine tab with gains typed over the machine's, not saved yet.
async function typeGains(page, machine) {
  Object.assign(machine.settings, { pid: '10,1,100,0' });
  await page.goto('/settings/machine');
  await page.getByText('Heating Parameters').click();
  const gains = page.getByLabel('PID Values');
  await expect(gains).toHaveValue('10,1,100');
  await gains.fill('20,2,200');
  return gains;
}

test('gains of an autotune that finishes before the save goes out are not overwritten', async ({
  page,
  machine,
}) => {
  const gains = await typeGains(page, machine);
  // The page reads the machine's settings before it sends the save.
  let answer;
  const held = new Promise(resolve => (answer = resolve));
  const reading = page.waitForRequest('**/api/settings');
  await page.route('**/api/settings', async route => {
    if (route.request().method() === 'GET') await held;
    return route.fallback();
  });
  page.on('dialog', dialog => dialog.accept());
  const save = page.getByRole('button', { name: 'Save Settings' });
  await save.click();
  await reading;
  autotune(machine, '30,3,300,0');
  await expect(gains).toHaveValue('30,3,300');
  answer();
  await expect(save).toBeEnabled();
  expect(machine.settingsSaves).toEqual([{}]);
  await expect(gains).toHaveValue('30,3,300');
});

test('gains of an autotune that finishes while the page asks to confirm are not overwritten', async ({
  page,
  machine,
}) => {
  // A dialog stops the page, and a message that arrives meanwhile is handled after it. Done in the page, because the
  // mocked socket's own messages reach Firefox at an unknown time after a dialog, unlike a real one's.
  await page.addInitScript(() => {
    const sockets = [];
    window.WebSocket = class extends window.WebSocket {
      constructor(...args) {
        super(...args);
        sockets.push(this);
      }
    };
    window.confirm = () => {
      const data = JSON.stringify({ tp: 'evt:autotune-result', pid: '30,3,300,0' });
      setTimeout(() => sockets.at(-1).dispatchEvent(new MessageEvent('message', { data })));
      return true;
    };
  });
  const gains = await typeGains(page, machine);
  await page.route('**/api/settings', route => {
    // The machine has stored the new gains by the time the save arrives.
    if (route.request().method() === 'POST') machine.settings.pid = '30,3,300,0';
    return route.fallback();
  });
  const save = page.getByRole('button', { name: 'Save Settings' });
  await save.click();
  await expect(gains).toHaveValue('30,3,300');
  await expect(save).toBeEnabled();
  expect(machine.settingsSaves).toEqual([{}]);
});

test('a second autotune during the read after a save shows its gains', async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, { pid: '10,1,100,0', temperatureOffset: 5 });
  let reads = 0;
  await page.goto('/settings/machine');
  await page.getByText('Heating Parameters').click();
  const gains = page.getByLabel('PID Values');
  await expect(gains).toHaveValue('10,1,100');
  await page.route('**/api/settings', async route => {
    if (route.request().method() === 'POST') {
      autotune(machine, '30,3,300,0');
      await expect(gains).toHaveValue('30,3,300');
    } else if (++reads === 2) {
      // The read before the save is the first. This answer is from before the second autotune.
      const json = { ...machine.settings };
      autotune(machine, '40,4,400,0');
      await expect(gains).toHaveValue('40,4,400');
      return route.fulfill({ json });
    }
    return route.fallback();
  });
  page.on('dialog', dialog => dialog.accept());
  await page.getByLabel('Temperature Offset (°C)').fill('6');
  const save = page.getByRole('button', { name: 'Save Settings' });
  await save.click();
  await expect(save).toBeDisabled();
  await expect(save).toBeEnabled();
  await expect(gains).toHaveValue('40,4,400');
});

test('the dashboard takes over a clock format another client set, after a save', async ({
  page,
  machine,
}) => {
  // The card with the times needs a window 700 px high, more than the phone's.
  await page.setViewportSize({ width: 1280, height: 800 });
  await page.addInitScript(() => localStorage.setItem('dashboardShowRecentShots', 'true'));
  machine.saveShot(Buffer.alloc(0), { profile: 'Classic' });
  Object.assign(machine.settings, { clock24hFormat: false, standbyTimeout: 900 });
  await page.goto('/settings/general');
  await expect(page.locator('#standbyTimeout')).toHaveValue('900');

  machine.settings.clock24hFormat = true;
  await page.locator('#standbyTimeout').fill('600');
  const save = page.getByRole('button', { name: 'Save Settings' });
  await save.click();
  await expect(page.locator('#clock24hFormat')).toBeChecked();
  await expect(save).toBeEnabled();
  // Through a link: a page load would read the format from the machine.
  await page.evaluate(() => {
    const link = document.createElement('a');
    link.href = '/';
    document.body.append(link);
    link.click();
    link.remove();
  });
  // The page holds the date twice, for narrow and wide screens.
  const date = page.getByText(/2026, \d\d:\d\d/).filter({ visible: true });
  await expect(date).toHaveText(/\d\d:\d\d$/);
});

test('an import that was stored is not sent again when the read after the save fails', async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, { pid: '10,1,100,0', standbyTimeout: 900 });
  await page.goto('/settings/machine');
  await page.getByText('Heating Parameters').click();
  const gains = page.getByLabel('PID Values');
  await expect(gains).toHaveValue('10,1,100');
  await page.locator('#settingsImport').setInputFiles({
    name: 'settings.json',
    mimeType: 'application/json',
    buffer: Buffer.from('{"standbyTimeout": 900}'),
  });
  await expect(page.getByRole('button', { name: 'Discard' })).toBeVisible();
  let reads = 0;
  await page.route('**/api/settings', async route => {
    if (route.request().method() === 'POST') {
      if (machine.settingsSaves.length === 0) {
        autotune(machine, '30,3,300,0');
        await expect(gains).toHaveValue('30,3,300');
      }
    } else if (++reads === 2) {
      // The read before the save is the first.
      return route.fulfill({ status: 500, json: {} });
    }
    return route.fallback();
  });
  const save = page.locator('form').getByRole('button', { name: 'Save Settings' });
  const failed = page.waitForEvent('dialog').then(dialog => dialog.dismiss());
  await save.click();
  await failed;
  await expect(save).toBeEnabled();
  // Discarding a stored import would show values the machine no longer has.
  await expect(page.getByRole('button', { name: 'Discard' })).toBeHidden();
  await save.click();
  await expect.poll(() => machine.settingsSaves).toEqual([{ standbyTimeout: '900' }, {}]);
});

test('an imported Smart Dose value that was saved by itself is not sent again', async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, {
    smartDoseActive: true,
    smartDoseMode: 'cup',
    dosingCupWeight: 50,
    portafilterWeight: 500,
  });
  await page.goto('/settings/plugins');
  const mode = page.getByRole('group', { name: 'Dosing mode' });
  const cup = mode.getByRole('button', { name: 'Dosing Cup' });
  const portafilter = mode.getByRole('button', { name: 'Portafilter' });
  await expect(cup).toHaveAttribute('aria-pressed', 'true');
  await page.locator('#settingsImport').setInputFiles({
    name: 'settings.json',
    mimeType: 'application/json',
    buffer: Buffer.from('{"smartDoseMode": "automatic"}'),
  });
  await expect(cup).toHaveAttribute('aria-pressed', 'false');
  await portafilter.click();
  await expect(page.getByText('Saved automatically.')).toBeVisible();
  await expect(portafilter).toHaveAttribute('aria-pressed', 'true');

  await page.locator('form').getByRole('button', { name: 'Save Settings' }).click();
  await expect.poll(() => machine.settingsSaves).toEqual([{ smartDoseMode: 'portafilter' }, {}]);
});
