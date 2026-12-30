import { test, expect, PROFILES } from './machine.js';

const [classic, nineBar] = PROFILES;

const title = page => page.getByLabel('Enter a name for this profile');
const phase = (page, number) =>
  page.getByRole('group', { name: `Phase ${number} configuration`, exact: true });
const save = page => page.getByRole('button', { name: 'Save profile', exact: true });

test('saves an edited simple profile and leaves the rest of it alone', async ({
  page,
  machine,
}) => {
  await page.goto('/profiles/classic');
  await expect(page.getByRole('heading', { name: 'Edit Classic' })).toBeVisible();
  await expect(title(page)).toHaveValue('Classic');
  await expect(phase(page, 2).getByLabel('Target weight in grams')).toHaveValue('36');

  await title(page).fill('Classic long');
  await page.getByLabel('Dose in g', { exact: true }).fill('18');
  await phase(page, 2).getByLabel('Target weight in grams').fill('50');
  await phase(page, 1).getByRole('button', { name: 'Pump off' }).click();
  await save(page).click();

  await expect(page).toHaveURL('/profiles');
  await expect(page.getByText('Classic long').first()).toBeVisible();
  const [soak, pull] = classic.phases;
  expect(machine.sent('req:profiles:save').map(r => r.profile)).toEqual([
    {
      ...classic,
      label: 'Classic long',
      dose: '18',
      phases: [
        { ...soak, pump: 0 },
        { ...pull, targets: [{ type: 'volumetric', value: 50 }] },
      ],
    },
  ]);
});

test('creates a simple profile', async ({ page, machine }) => {
  await page.goto('/profiles/new');
  await page.getByRole('button', { name: 'Select simple profile type' }).click();
  await title(page).fill('Mine');
  await page.getByRole('button', { name: 'Add new brew phase' }).click();
  await phase(page, 4).getByLabel('Enter a name for this phase').fill('Tail');
  await phase(page, 4).getByLabel('Duration in seconds').fill('5');
  await phase(page, 2).getByRole('button', { name: 'Delete phase 2' }).click();
  await save(page).click();

  await expect(page).toHaveURL('/profiles');
  await expect(page.getByText('Mine', { exact: true }).first()).toBeVisible();
  const [{ profile }] = machine.sent('req:profiles:save');
  expect(profile).toMatchObject({ label: 'Mine', type: 'standard', temperature: 93 });
  // The shot log keeps 31 characters of an id.
  expect(profile.id).toMatch(/^[0-9a-f]{10}$/);
  expect(machine.sent('req:profiles:favorite').map(r => r.id)).toEqual([profile.id]);
  expect(profile.phases.map(p => p.name)).toEqual(['Pump', 'Pump', 'Tail']);
});

test('edits the phases of a pro profile', async ({ page, machine }) => {
  await page.goto('/profiles/nine-bar');
  await expect(phase(page, 1).getByLabel('Enter a name for this phase')).toHaveValue('Fill');

  await page.getByRole('button', { name: 'Next' }).click();
  await expect(phase(page, 2).getByLabel('Pressure in bar')).toHaveValue('9');
  await phase(page, 2).getByLabel('Pressure in bar').fill('8.5');
  await phase(page, 2).getByRole('button', { name: 'Ease Out', exact: true }).click();
  await save(page).click();

  await expect(page).toHaveURL('/profiles');
  const [fill, hold] = nineBar.phases;
  expect(machine.sent('req:profiles:save').map(r => r.profile)).toEqual([
    {
      ...nineBar,
      phases: [
        fill,
        {
          ...hold,
          pump: { ...hold.pump, pressure: 8.5 },
          transition: { ...hold.transition, type: 'ease-out' },
        },
      ],
    },
  ]);
});

test('converts a simple profile to a pro one', async ({ page, machine }) => {
  await page.goto('/profiles/classic');
  await page.getByRole('button', { name: 'Convert to Pro' }).click();
  await phase(page, 1).getByRole('button', { name: 'Pump pressure mode' }).click();
  await phase(page, 1).getByLabel('Pressure in bar').fill('3');
  await save(page).click();

  await expect(page).toHaveURL('/profiles');
  const [{ profile }] = machine.sent('req:profiles:save');
  expect(profile).toMatchObject({ id: 'classic', type: 'pro' });
  expect(profile.phases[0].pump).toEqual({ target: 'pressure', pressure: 3, flow: 0 });
});

test('keeps the edits when the machine refuses the save', async ({ page, machine }) => {
  machine.handlers['req:profiles:save'] = () => ({ error: 'Invalid profile' });
  await page.goto('/profiles/classic');
  await title(page).fill('Refused');
  await save(page).click();

  await expect.poll(() => machine.sent('req:profiles:save').length).toBe(1);
  await expect(save(page)).toBeEnabled();
  await expect(page).toHaveURL('/profiles/classic');
  await expect(title(page)).toHaveValue('Refused');
});

for (const id of ['classic', 'new']) {
  test(`keeps unsaved edits of /profiles/${id} when the connection drops`, async ({
    page,
    machine,
  }) => {
    await page.goto(`/profiles/${id}`);
    if (id === 'new')
      await page.getByRole('button', { name: 'Select simple profile type' }).click();
    await title(page).fill('Unsaved');
    // A save without a connection fails, and can be repeated.
    await machine.drop();
    await save(page).click();
    await expect(save(page)).toBeEnabled();
    expect(machine.sent('req:profiles:save')).toEqual([]);

    const before = machine.sent('req:profiles:list').length;
    // The page asks for the profiles again once it is back.
    await expect.poll(() => machine.sent('req:profiles:list').length).toBeGreaterThan(before);
    await expect(title(page)).toHaveValue('Unsaved');
    await save(page).click();
    await expect(page).toHaveURL('/profiles');
    expect(machine.sent('req:profiles:save').map(r => r.profile.label)).toEqual(['Unsaved']);
  });
}

for (const stored of [true, false]) {
  test(`saves a new profile once when the first save ${stored ? 'loses its reply' : 'never arrives'}`, async ({
    page,
    machine,
  }) => {
    await page.clock.install();
    const answer = machine.handlers['req:profiles:save'];
    machine.handlers['req:profiles:save'] = request => {
      if (stored) answer(request);
      return null;
    };
    await page.goto('/profiles/new');
    await page.getByRole('button', { name: 'Select simple profile type' }).click();
    // The name of a profile the machine already has, which must stay as it is.
    await title(page).fill('Classic');
    await save(page).click();
    await expect.poll(() => machine.sent('req:profiles:save').length).toBe(1);
    // The page gives up on a reply after 30 s.
    await page.clock.fastForward(31000);
    await expect(save(page)).toBeEnabled();

    machine.handlers['req:profiles:save'] = answer;
    await title(page).fill('Mine');
    await save(page).click();
    await expect(page).toHaveURL('/profiles');
    expect(machine.profiles.map(p => p.label)).toEqual(['Classic', 'Nine bar', 'Mine']);
  });
}

test('saves a new profile again beside one another client gave the same name', async ({
  page,
  machine,
}) => {
  await page.clock.install();
  const answer = machine.handlers['req:profiles:save'];
  machine.handlers['req:profiles:save'] = () => null;
  await page.goto('/profiles/new');
  await page.getByRole('button', { name: 'Select simple profile type' }).click();
  await title(page).fill('Mine');
  await save(page).click();
  await expect.poll(() => machine.sent('req:profiles:save').length).toBe(1);
  // The page gives up on a reply after 30 s.
  await page.clock.fastForward(31000);
  await expect(save(page)).toBeEnabled();

  const other = { ...classic, id: 'other', label: 'Mine' };
  machine.profiles.push(other);
  machine.handlers['req:profiles:save'] = answer;
  await save(page).click();
  await expect(page).toHaveURL('/profiles');
  expect(machine.profiles.map(p => p.label)).toEqual(['Classic', 'Nine bar', 'Mine', 'Mine']);
  expect(machine.profiles.find(p => p.id === 'other')).toEqual(other);
});

test('favorites the new profile when another one is opened during the save', async ({
  page,
  machine,
}) => {
  const answer = machine.handlers['req:profiles:save'];
  machine.handlers['req:profiles:save'] = () => null;
  await page.goto('/profiles/classic');
  await expect(title(page)).toHaveValue('Classic');
  // From one profile straight to the other, so that Back returns to the first without the list in between.
  await page.evaluate(() => {
    const link = document.createElement('a');
    link.href = '/profiles/new';
    document.body.append(link);
    link.click();
    link.remove();
  });
  await page.getByRole('button', { name: 'Select simple profile type' }).click();
  await title(page).fill('Mine');
  await save(page).click();
  await expect.poll(() => machine.sent('req:profiles:save').length).toBe(1);
  await page.goBack();
  await expect(title(page)).toHaveValue('Classic');

  const [request] = machine.sent('req:profiles:save');
  machine.event({ tp: 'res:profiles:save', rid: request.rid, ...answer(request) });
  await expect
    .poll(() => machine.sent('req:profiles:favorite').map(r => r.id))
    .toEqual([request.profile.id]);
});
