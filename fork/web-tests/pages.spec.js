import { test, expect } from './machine.js';
import { shotFile } from './shot-files.js';

const SHOT = shotFile(
  [{ name: 'Pull', seconds: 25, pressure: 9, flow: 2, weightFlow: 1.5, temperature: 93 }],
  'Classic',
);

// Something each page shows on a wide screen and on a phone, which has no card titles.
const PAGES = {
  '/': page => page.getByRole('button', { name: 'Start', exact: true }),
  '/profiles': page => page.getByRole('group', { name: 'Nine bar', exact: true }),
  '/drinks': page => page.getByRole('button', { name: 'New drink' }),
  '/history': page => page.getByRole('heading', { name: 'Classic' }),
  '/analyzer': page => page.getByRole('heading', { name: 'Deep Dive Shot Analyzer' }),
  '/analyzer/internal/1': page => page.getByRole('button', { name: 'Classic', exact: true }),
  '/statistics': page => page.getByRole('heading', { name: 'Statistics', exact: true }),
  '/dashboard-settings': page => page.getByLabel('Dashboard Layout'),
  '/settings/general': page => page.getByLabel('Startup Profile'),
  '/settings/machine': page => page.getByLabel('Machine configuration', { exact: true }),
  '/settings/bluetooth': page => page.getByRole('button', { name: 'Scan for Devices' }),
  '/settings/calibration': page => page.getByRole('button', { name: 'Start cooling' }),
  '/settings/plugins': page => page.getByText('Homekit').first(),
  '/settings/system': page => page.getByText('Mocked machine'),
  '/setup': page => page.getByRole('heading', { name: 'Welcome to GaggiMate' }),
  '/no-such-page': page => page.getByRole('heading', { name: '404' }),
};

// The fixture fails a page that raises an exception or asks for something the machine does not know.
for (const [path, content] of Object.entries(PAGES)) {
  test(`${path} opens`, async ({ page, machine }) => {
    machine.saveShot(SHOT, { profile: 'Classic', seconds: 25, weight: 37.5 });
    await page.goto(path);
    await expect(content(page)).toBeVisible();
  });
}

test('the menu leads to the other pages', async ({ page }) => {
  await page.goto('/');
  // A phone has a button for the menu, which closes again after each page.
  await expect(PAGES['/'](page)).toBeVisible();
  const openMenu = page.locator('button:has([data-icon="bars"])');
  const phone = await openMenu.isVisible();
  for (const [name, path] of [
    ['Profiles', '/profiles'],
    ['Shot History', '/history'],
    ['Settings', '/settings'],
    ['Dashboard', '/'],
  ]) {
    if (phone) await openMenu.click();
    await page.getByRole('link', { name, exact: true }).click();
    await expect(page).toHaveURL(
      url => url.pathname === path || url.pathname.startsWith(`${path}/`),
    );
  }
  await expect(PAGES['/'](page)).toBeVisible();
});
