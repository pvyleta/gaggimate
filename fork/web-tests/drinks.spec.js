import { test, expect, DRINKS } from './machine.js';

const [espresso, cappuccino] = DRINKS;

const list = page => page.getByTestId('drinks-list').getByRole('listitem');
const preview = page => page.getByTestId('drinks-preview');
const name = page => page.getByTestId('drink-name');
const weight = page => page.getByTestId('drink-weight');
const steam = page => page.getByTestId('drink-steam');
const steamBadge = scope => scope.getByTestId('steam-badge');
const save = page => page.getByTestId('drinks-save');
const savedDrinks = machine => machine.sent('req:drinks:save').map(r => r.drinks);

test('shows the drinks of the machine, the first as the default', async ({ page }) => {
  await page.goto('/drinks');
  await expect(list(page)).toHaveCount(2);
  // Without a weight of its own, a drink shows its profile's.
  await expect(list(page).nth(0)).toContainText('36 g · Classic');
  await expect(list(page).nth(0)).toContainText('Default');
  await expect(list(page).nth(1)).toContainText('38 g · Nine bar');
  await expect(preview(page)).toContainText('Cappuccino');
  await expect(name(page)).toHaveValue('Espresso');
  await expect(save(page)).toBeDisabled();
});

test('saves an edited drink', async ({ page, machine }) => {
  await page.goto('/drinks');
  await list(page).nth(0).getByRole('button').click();
  await name(page).fill(' Morning ');
  await weight(page).fill('42');
  await page.getByTestId('drink-profile').selectOption({ label: 'Nine bar' });
  await expect(steamBadge(list(page).nth(0))).toHaveCount(0);
  await steam(page).check();
  await expect(steamBadge(list(page).nth(0))).toBeVisible();
  await expect(steamBadge(preview(page))).toHaveCount(2);
  await page.getByLabel('Back to brew temperature after (min)').fill('8');
  await expect(preview(page)).toContainText('Morning');
  await expect(list(page).nth(0)).toContainText('42 g · Nine bar');
  await save(page).click();

  await expect(page.getByText('Saved.')).toBeVisible();
  await expect(save(page)).toBeDisabled();
  expect(savedDrinks(machine)).toEqual([
    [
      {
        ...espresso,
        name: 'Morning',
        profile: 'nine-bar',
        weight: 42,
        after: 'steam',
        steamTimeout: 8,
      },
      cappuccino,
    ],
  ]);
});

test('takes steam off a drink', async ({ page, machine }) => {
  await page.goto('/drinks');
  await list(page).nth(1).getByRole('button').click();
  await expect(steam(page)).toBeChecked();
  await steam(page).uncheck();
  await expect(steamBadge(list(page).nth(1))).toHaveCount(0);
  await save(page).click();

  await expect(page.getByText('Saved.')).toBeVisible();
  expect(savedDrinks(machine)).toEqual([[espresso, { ...cappuccino, after: 'none' }]]);
});

test('adds a drink and deletes another', async ({ page, machine }) => {
  await page.goto('/drinks');
  await page.getByRole('button', { name: 'New drink' }).click();
  await name(page).fill('Lungo');
  await list(page).nth(0).getByRole('button').click();
  await page.getByRole('button', { name: 'Delete drink' }).click();
  await save(page).click();

  await expect(page.getByText('Saved.')).toBeVisible();
  const [drinks] = savedDrinks(machine);
  expect(drinks.map(d => d.name)).toEqual(['Cappuccino', 'Lungo']);
  expect(drinks[1]).toMatchObject({ id: 'd3', profile: 'classic', weight: 0, after: 'none' });
});

test('changes the default drink by dragging', async ({ page, machine }) => {
  await page.goto('/drinks');
  await list(page).nth(1).locator('.drag-handle').hover();
  const { x, y } = await list(page).nth(0).boundingBox();
  await page.mouse.down();
  await page.mouse.move(x + 20, y + 4, { steps: 10 });
  // Let go only once the row has moved, as a person does: on an iPhone, Sortable looks where the finger is every 50 ms.
  await expect(list(page).nth(0)).toContainText('Cappuccino');
  await page.mouse.up();
  await expect(list(page).nth(0)).toContainText('Cappuccino');
  await expect(list(page).nth(0)).toContainText('Default');
  await save(page).click();

  await expect(page.getByText('Saved.')).toBeVisible();
  expect(savedDrinks(machine)).toEqual([[cappuccino, espresso]]);
});

test('does not save a drink the machine would refuse', async ({ page }) => {
  await page.goto('/drinks');
  await weight(page).fill('900');
  await expect(page.getByText('Use 5 to 500 g')).toBeVisible();
  await expect(save(page)).toBeDisabled();

  await list(page).nth(1).getByRole('button').click();
  await expect(page.getByText('Fix Espresso before saving.')).toBeVisible();
  await expect(save(page)).toBeDisabled();
});

test('shows why the machine refused a save, and keeps the edits', async ({ page, machine }) => {
  machine.handlers['req:drinks:save'] = () => ({ error: 'Could not write drinks' });
  await page.goto('/drinks');
  await name(page).fill('Refused');
  await save(page).click();
  await expect(page.getByText('Could not write drinks')).toBeVisible();
  await expect(name(page)).toHaveValue('Refused');
  await expect(save(page)).toBeEnabled();
});

test('does not overwrite drinks that changed elsewhere since', async ({ page, machine }) => {
  await page.goto('/drinks');
  await name(page).fill('Mine');
  machine.drinksRev++;
  await save(page).click();
  await expect(page.getByText('The drinks changed elsewhere')).toBeVisible();
  expect(machine.drinks[0].name).toBe('Espresso');
});

test('offers to grind first only with a grinder', async ({ page, machine }) => {
  const grind = page.getByTestId('drink-grind');
  await page.goto('/drinks');
  await expect(name(page)).toBeVisible();
  await expect(grind).not.toBeAttached();

  machine.grindAvailable = true;
  await page.reload();
  await grind.check();
  await save(page).click();
  await expect(page.getByText('Saved.')).toBeVisible();
  expect(savedDrinks(machine)).toEqual([[{ ...espresso, grind: true }, cappuccino]]);
});

test('keeps unsaved edits when the connection drops', async ({ page, machine }) => {
  await page.goto('/drinks');
  await name(page).fill('Unsaved');
  const before = machine.sent('req:profiles:list').length;
  await machine.drop();
  // The page asks for the profiles again once it is back.
  await expect.poll(() => machine.sent('req:profiles:list').length).toBeGreaterThan(before);
  await expect(name(page)).toHaveValue('Unsaved');
  await save(page).click();
  await expect(page.getByText('Saved.')).toBeVisible();
  expect(savedDrinks(machine)[0][0].name).toBe('Unsaved');
});

test('is in the menu only when the machine keeps drinks', async ({ page, machine }) => {
  const entry = page.locator('a[href="/drinks"]').first();
  await page.goto('/profiles');
  await expect(entry).toBeAttached();

  machine.handlers['req:drinks:list'] = () => ({ error: 'Drinks unavailable' });
  const before = machine.sent('req:drinks:list').length;
  await page.reload();
  await expect.poll(() => machine.sent('req:drinks:list').length).toBeGreaterThan(before);
  await expect(entry).not.toBeAttached();
});
