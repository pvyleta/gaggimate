import { readFileSync } from 'node:fs';
import { test, expect, PROFILES } from './machine.js';

const [classic, nineBar] = PROFILES;
const FLUSH = { ...classic, id: 'flush', label: 'Flush', utility: true, favorite: false };

const card = (page, label) => page.getByRole('group', { name: label, exact: true });
const selected = (page, label) => page.getByLabel(`Select ${label} profile`);
const labels = page => page.locator('.profile-card-container span[id$="-title"]');

// A wide screen shows a card's actions as buttons, a phone in a menu.
async function act(page, label, action) {
  const menu = page.getByRole('button', { name: `Open actions menu for ${label} profile` });
  if (await menu.isVisible()) {
    if (!(await page.getByRole('menu').isVisible())) await menu.click();
    await page.getByRole('menuitem', { name: action, exact: true }).click();
  } else {
    await card(page, label).getByRole('button', { name: action, exact: true }).click();
  }
}

async function open(page, path = '/profiles') {
  await page.goto(path);
  await expect(card(page, 'Classic')).toBeVisible();
}

test('selects a profile', async ({ page, machine }) => {
  await open(page);
  await expect(selected(page, 'Classic')).toBeChecked();
  await selected(page, 'Nine bar').click();
  await expect(selected(page, 'Nine bar')).toBeChecked();
  await expect(selected(page, 'Classic')).not.toBeChecked();
  expect(machine.sent('req:profiles:select').map(r => r.id)).toEqual(['nine-bar']);
});

test('the check stays with the selected profile when the machine refuses another', async ({
  page,
  machine,
}) => {
  machine.handlers['req:profiles:select'] = () => ({ error: 'Profile not found' });
  await open(page);
  await selected(page, 'Nine bar').click();
  await expect.poll(() => machine.sent('req:profiles:select').length).toBe(1);
  await expect(selected(page, 'Nine bar')).toBeEnabled();
  await expect(selected(page, 'Nine bar')).not.toBeChecked();
  await expect(selected(page, 'Classic')).toBeChecked();
});

test('adds and removes a favorite, but never the last one', async ({ page, machine }) => {
  await open(page);
  await act(page, 'Nine bar', 'Remove Nine bar from favorites');
  await expect.poll(() => machine.profiles.map(p => p.favorite)).toEqual([true, false]);
  const menu = page.getByRole('button', { name: 'Open actions menu for Classic profile' });
  if (await menu.isVisible()) await menu.click();
  await expect(
    page.getByLabel('Remove Classic from favorites').filter({ visible: true }),
  ).toBeDisabled();

  if (await menu.isVisible()) await page.keyboard.press('Escape');
  await act(page, 'Nine bar', 'Add Nine bar to favorites');
  await expect.poll(() => machine.profiles.map(p => p.favorite)).toEqual([true, true]);
});

test('deletes a profile on the second press', async ({ page, machine }) => {
  await open(page);
  await act(page, 'Nine bar', 'Delete Nine bar profile');
  await expect(card(page, 'Nine bar')).toBeVisible();
  expect(machine.sent('req:profiles:delete')).toEqual([]);
  await act(page, 'Nine bar', 'Confirm deletion of Nine bar profile');
  await expect(card(page, 'Nine bar')).toBeHidden();
  expect(machine.profiles.map(p => p.id)).toEqual(['classic']);
});

test('keeps a profile the machine refuses to delete', async ({ page, machine }) => {
  machine.handlers['req:profiles:delete'] = () => ({ error: 'Delete failed' });
  await open(page);
  await act(page, 'Nine bar', 'Delete Nine bar profile');
  await act(page, 'Nine bar', 'Confirm deletion of Nine bar profile');
  await expect.poll(() => machine.sent('req:profiles:delete').length).toBe(1);
  // The page asks the machine what is left.
  await expect.poll(() => machine.sent('req:profiles:list').length).toBeGreaterThan(1);
  await expect(card(page, 'Nine bar')).toBeVisible();
});

test('duplicates a profile as a new one', async ({ page, machine }) => {
  await open(page);
  await act(page, 'Nine bar', 'Duplicate Nine bar profile');
  await expect(card(page, 'Nine bar Copy')).toBeVisible();
  const { id, favorite, selected: isSelected, ...rest } = nineBar;
  expect(machine.sent('req:profiles:save').map(r => r.profile)).toEqual([
    { ...rest, label: 'Nine bar Copy' },
  ]);
});

test('changes the order with the buttons and by dragging', async ({ page, machine }) => {
  machine.profiles.push({ ...classic, id: 'third', label: 'Third', selected: false });
  await open(page);
  await page.getByRole('button', { name: 'Move Classic to bottom' }).click();
  await expect(labels(page)).toHaveText(['Nine bar', 'Third', 'Classic']);
  await expect
    .poll(() => machine.sent('req:profiles:reorder').at(-1)?.order)
    .toEqual(['nine-bar', 'third', 'classic']);

  const { x, y, width, height } = await card(page, 'Nine bar')
    .locator('.drag-handle')
    .boundingBox();
  await page.mouse.move(x + width / 2, y + height / 2);
  await page.mouse.down();
  // The cards shrink during a drag, so move on only until the list has made room.
  let down = 0;
  await expect(async () => {
    await page.mouse.move(x + width / 2, y + height / 2 + (down += 10));
    await expect(labels(page).first()).toHaveText('Third', { timeout: 200 });
  }).toPass({ intervals: [0] });
  await page.mouse.up();
  await expect
    .poll(() => machine.sent('req:profiles:reorder').at(-1).order)
    .toEqual(['third', 'nine-bar', 'classic']);
});

test('finds profiles by name and description', async ({ page }) => {
  await open(page);
  await page.getByPlaceholder('Search...').fill('NINE');
  await expect(labels(page)).toHaveText(['Nine bar']);
  await page.getByPlaceholder('Search...').fill('full power');
  await expect(labels(page)).toHaveText(['Classic']);
});

test('imports the profiles it exported', async ({ page, machine }) => {
  await open(page);
  const download = page.waitForEvent('download');
  await page.getByRole('button', { name: 'Export all profiles' }).click();
  const path = await (await download).path();
  const exported = JSON.parse(readFileSync(path, 'utf8'));
  expect(exported.map(p => p.label)).toEqual(['Classic', 'Nine bar']);
  expect(exported.some(p => 'id' in p || 'selected' in p || 'favorite' in p)).toBe(false);

  machine.profiles = [machine.profiles[0]];
  await page.locator('#profileImport').setInputFiles({
    name: 'profiles.json',
    mimeType: 'application/json',
    buffer: Buffer.from(JSON.stringify(exported)),
  });
  await expect(labels(page)).toHaveText(['Classic', 'Classic', 'Nine bar']);
  expect(machine.sent('req:profiles:save').map(r => r.profile)).toEqual(exported);
});

test('"Delete all" keeps the selected profile and the built-in ones', async ({ page, machine }) => {
  machine.profiles.push(structuredClone(FLUSH));
  await open(page);
  await page.getByRole('button', { name: 'Delete all profiles' }).click();
  expect(machine.sent('req:profiles:delete')).toEqual([]);
  await page.getByRole('button', { name: 'Confirm deletion', exact: true }).click();
  await expect.poll(() => machine.profiles.map(p => p.id)).toEqual(['classic', 'flush']);
  await expect(labels(page)).toHaveText(['Classic']);
  await page.getByRole('tab', { name: 'Switch to utility tab' }).click();
  await expect(labels(page)).toHaveText(['Flush']);
});
