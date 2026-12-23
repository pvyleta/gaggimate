import { test, expect } from './machine.js';

// A page change that also closes the tooltip, such as deleting a phase, moves it once more on its way out.
test('a tooltip that closes while the page moves raises no exception', async ({ page }) => {
  await page.goto('/profiles/classic');
  const button = page.getByRole('button', { name: 'Delete phase 1' });
  await button.hover();
  await expect(page.getByRole('tooltip')).toBeVisible();

  await button.evaluate(async element => {
    element.parentElement.dispatchEvent(new MouseEvent('mouseleave'));
    // Preact removes the tooltip in a microtask, and the tooltip stops following the page only after the next frame.
    for (let i = 0; i < 5; i++) {
      await Promise.resolve();
      window.dispatchEvent(new Event('resize'));
    }
  });
  await expect(page.getByRole('tooltip')).toBeHidden();
});
