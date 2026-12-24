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
