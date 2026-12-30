import { readFileSync } from 'node:fs';
import { test, expect } from './machine.js';
import { shotFile } from './shot-files.js';

const PHASES = [
  { name: 'Soak', seconds: 5, pressure: 2, flow: 3, temperature: 93 },
  { name: 'Pull', seconds: 25, pressure: 9, flow: 2, weightFlow: 1.5, temperature: 93 },
];

const titles = page => page.locator('h3');
const button = (page, name) => page.getByRole('button', { name, exact: true });
// The list shows the newest shot first, so shot 1 is the last.
const expand = page => button(page, 'Expand shot details').last();

async function open(page, machine) {
  for (const info of [
    { profile: 'Classic', seconds: 30, weight: 37.5 },
    { profile: 'Nine bar', seconds: 20, weight: 30, rating: 4 },
    { profile: 'Classic', seconds: 25, weight: 40 },
  ])
    machine.saveShot(shotFile(PHASES, info.profile), info);
  await page.goto('/history');
  await expect(titles(page)).toHaveText(['Classic', 'Nine bar', 'Classic']);
}

test('opens a shot and saves its notes', async ({ page, machine }) => {
  await open(page, machine);
  await expect(page.getByText('37.5g')).toBeVisible();
  await expand(page).click();
  await expect(page.locator('canvas').first()).toBeVisible();
  await expect(page.getByText('No notes added')).toBeVisible();

  await button(page, 'Edit').click();
  await button(page, '★').nth(4).click();
  await page.getByPlaceholder('18.0').fill('18');
  await page.getByPlaceholder('36.0').fill('36');
  await page.getByPlaceholder('Tasting notes').fill('Sweet');
  await button(page, 'Save').click();
  await expect(button(page, 'Edit')).toBeVisible();
  await expect(page.getByText('1:2.00', { exact: true })).toBeVisible();
  await expect(page.getByText('5/5')).toBeVisible();
  expect(machine.sent('req:history:notes:save')).toMatchObject([
    { id: '1', notes: { rating: 5, doseIn: '18', doseOut: '36', ratio: '2.00', notes: 'Sweet' } },
  ]);

  await page.reload();
  await expand(page).click();
  await expect(page.getByText('Sweet')).toBeVisible();
});

test('Cancel puts the stored notes back', async ({ page, machine }) => {
  await open(page, machine);
  await expand(page).click();
  const notes = page.getByPlaceholder('Tasting notes');

  await button(page, 'Edit').click();
  await notes.fill('Never saved');
  await button(page, '★').nth(1).click();
  await button(page, 'Cancel').click();
  await expect(page.getByText('No notes added')).toBeVisible();
  await expect(page.locator('button.text-yellow-400')).toHaveCount(0);

  await button(page, 'Edit').click();
  await notes.fill('Sweet');
  await button(page, 'Save').click();
  await button(page, 'Edit').click();
  await notes.fill('Sour');
  await button(page, 'Cancel').click();
  await expect(page.getByText('Sweet')).toBeVisible();
  expect(machine.sent('req:history:notes:save')).toHaveLength(1);
});

test('keeps notes the machine refused in edit mode', async ({ page, machine }) => {
  const save = machine.handlers['req:history:notes:save'];
  machine.handlers['req:history:notes:save'] = () => ({ error: 'Update in progress' });
  await open(page, machine);
  await expand(page).click();
  const notes = page.getByPlaceholder('Tasting notes');
  await button(page, 'Edit').click();
  await notes.fill('Sweet');
  await button(page, 'Save').click();
  await expect(page.getByText('Saving failed')).toBeVisible();
  await expect(notes).toHaveValue('Sweet');

  machine.handlers['req:history:notes:save'] = save;
  await button(page, 'Save').click();
  await expect(button(page, 'Edit')).toBeVisible();
  await expect(page.getByText('Saving failed')).toBeHidden();
  expect(machine.notes.get(1)).toMatchObject({ notes: 'Sweet' });

  machine.handlers['req:history:notes:save'] = () => ({ error: 'Save failed' });
  await button(page, 'Edit').click();
  await notes.fill('Sour');
  await button(page, 'Save').click();
  await expect(page.getByText('Saving failed')).toBeVisible();
  await button(page, 'Cancel').click();
  await expect(page.getByText('Sweet')).toBeVisible();
  await expect(page.getByText('Saving failed')).toBeHidden();
});

test('finds and sorts shots', async ({ page, machine }) => {
  await open(page, machine);
  const [sort, filter] = [page.locator('select').first(), page.locator('select').last()];
  await sort.selectOption('Shortest Duration');
  await expect(titles(page)).toHaveText(['Nine bar', 'Classic', 'Classic']);
  await filter.selectOption('Rated Only');
  await expect(titles(page)).toHaveText(['Nine bar']);
  await filter.selectOption('All Shots');
  await page.getByPlaceholder('Search...').fill('classic');
  await expect(titles(page)).toHaveText(['Classic', 'Classic']);
  await expect(page.getByText('2 of 3 shots')).toBeVisible();
});

test('deletes a shot on the second press', async ({ page, machine }) => {
  await open(page, machine);
  await button(page, 'Delete shot').first().click();
  expect(machine.sent('req:history:delete')).toEqual([]);
  await button(page, 'Confirm deletion of shot').click();
  await expect(titles(page)).toHaveText(['Nine bar', 'Classic']);
  expect([...machine.shots.keys()]).toEqual([1, 2]);
});

test('deletes the shots it found, and no others', async ({ page, machine }) => {
  await open(page, machine);
  await page.getByPlaceholder('Search...').fill('classic');
  await expect(titles(page)).toHaveCount(2);
  await button(page, 'Delete filtered shots').click();
  const question = page.getByRole('dialog', { name: 'Delete filtered shots?' });
  await question.getByRole('button', { name: 'Cancel' }).click();
  await expect(question).toBeHidden();
  expect(machine.sent('req:history:delete')).toEqual([]);

  await button(page, 'Delete filtered shots').click();
  await question.getByRole('button', { name: 'Delete 2 shots' }).click();
  await expect(titles(page)).toHaveText(['Nine bar']);
  expect([...machine.shots.keys()]).toEqual([2]);
});

test('deletes all shots, and waits until the machine is done', async ({ page, machine }) => {
  machine.handlers['req:history:delete-all'] = () => ({ msg: 'Delete started' });
  await open(page, machine);
  await button(page, 'Delete all shots').click();
  const question = page.getByRole('dialog', { name: 'Delete all shots?' });
  await question.getByRole('button', { name: 'Delete all' }).click();
  await expect(question.getByRole('button', { name: 'Deleting…' })).toBeDisabled();
  await expect.poll(() => machine.sent('req:history:delete-all').length).toBe(1);
  machine.shots.clear();
  machine.event({ tp: 'evt:history-delete-all', status: 'completed' });
  await expect(question).toBeHidden();
  await expect(page.getByText('No shots available')).toBeVisible();
});

test('exports the shots it found', async ({ page, machine }) => {
  await open(page, machine);
  await page.getByPlaceholder('Search...').fill('nine');
  await expect(titles(page)).toHaveCount(1);
  const download = page.waitForEvent('download');
  await button(page, 'Export filtered shots').click();
  const { count, shots } = JSON.parse(readFileSync(await (await download).path(), 'utf8'));
  expect(count).toBe(1);
  expect(shots[0]).toMatchObject({ id: '2', profile: 'Nine bar' });
  expect(shots[0].samples).toHaveLength(120);
});
