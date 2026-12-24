import { readFileSync } from 'node:fs';
import { test, expect } from './machine.js';

const definition = JSON.parse(
  readFileSync(new URL('../../web/src/data/machineProfiles/gaggia-classic.json', import.meta.url)),
);
const { id, name, revision, requires } = definition;
const HASH = '0e634b902d8ae98b';
const REFERENCE = JSON.stringify({ id, hash: HASH });
const AUTOTUNED = '40.1,0.9,200.5,0';

// The machine's saved settings, and its library, which tells the page each profile's current hash.
async function openMachineTab(page, machine, settings, hash = HASH) {
  Object.assign(machine.settings, {
    machineProfileSelection: REFERENCE,
    machineProfileBoard: 'Gaggiuino PCB v3',
    machineProfileCapabilities: { pressure: true, dualBoiler: false },
    pid: definition.settings.pid,
    temperatureOffset: definition.settings.temperatureOffset,
    pumpModelCoeffs: '10.205,5.521',
    momentaryButtons: false,
    ...settings,
  });
  await page.route('**/api/machine-profiles', route =>
    route.fulfill({ json: [{ id, name, revision, requires, hash }] }),
  );
  page.on('dialog', dialog => dialog.accept());
  await page.goto('/settings/machine');
  await expect(picker(page)).toBeEnabled();
}

const picker = page => page.getByLabel('Machine configuration', { exact: true });
const restore = (page, field) =>
  page.getByRole('button', { name: `Restore the profile's value: ${field}` });
const keepValues = page => page.getByRole('button', { name: 'Keep my current values' });

async function save(page, machine) {
  await page.getByRole('button', { name: 'Save Settings' }).click();
  await expect.poll(() => machine.settingsSaves.length).toBe(1);
  return machine.settingsSaves[0];
}

test('a value changed under a profile is saved alone, and the profile stays', async ({
  page,
  machine,
}) => {
  await openMachineTab(page, machine);
  await page.getByText('Heating Parameters').click();
  await page.getByLabel('Temperature Offset (°C)').fill('6');
  await expect(restore(page, 'Temperature offset (°C)')).toBeVisible();

  expect(await save(page, machine)).toEqual({ temperatureOffset: '6' });
  await expect(picker(page)).toHaveValue(id);
});

test('one changed value goes back to the profile, the other stays', async ({ page, machine }) => {
  await openMachineTab(page, machine, { pid: AUTOTUNED, temperatureOffset: 6 });
  await restore(page, 'Temperature offset (°C)').click();
  await expect(restore(page, 'Temperature offset (°C)')).toBeHidden();
  await expect(restore(page, 'PID and feedforward gains')).toBeVisible();

  expect(await save(page, machine)).toEqual({
    temperatureOffset: String(definition.settings.temperatureOffset),
  });
});

test('a custom machine takes a profile and keeps its values', async ({ page, machine }) => {
  await openMachineTab(page, machine, {
    machineProfileSelection: '',
    pid: AUTOTUNED,
    temperatureOffset: 6,
  });
  await picker(page).selectOption(id);
  await keepValues(page).click();
  await expect(keepValues(page)).toBeHidden();

  const saved = await save(page, machine);
  expect(JSON.parse(saved.machineProfileSelection).id).toBe(id);
  expect(saved).toMatchObject({ pid: AUTOTUNED, temperatureOffset: '6' });
});

test('an updated profile is reloaded without losing autotuned gains', async ({ page, machine }) => {
  await openMachineTab(page, machine, { pid: AUTOTUNED }, 'ffffffffffffffff');
  await page.getByRole('button', { name: 'Reload updated profile' }).click();
  await keepValues(page).click();

  const saved = await save(page, machine);
  expect(JSON.parse(saved.machineProfileSelection).id).toBe(id);
  expect(saved.pid).toBe(AUTOTUNED);
});

test('values typed after picking a profile survive keeping the others', async ({
  page,
  machine,
}) => {
  await openMachineTab(page, machine, {
    machineProfileSelection: '',
    pid: AUTOTUNED,
    temperatureOffset: 6,
  });
  await picker(page).selectOption(id);
  await page.getByText('Heating Parameters').click();
  await page.getByLabel('Temperature Offset (°C)').fill('7');
  await keepValues(page).click();

  expect(await save(page, machine)).toMatchObject({ pid: AUTOTUNED, temperatureOffset: '7' });
});

test('keeping values leaves the dual boiler hardware to the profile', async ({ page, machine }) => {
  const max = JSON.parse(
    readFileSync(
      new URL('../../web/src/data/machineProfiles/profitec-move-220v.json', import.meta.url),
    ),
  );
  const ownBeta = max.settings.ntcBrewBeta + 100;
  await openMachineTab(page, machine, {
    ...max.settings,
    machineProfileSelection: '',
    machineProfileCapabilities: { pressure: true, dualBoiler: true },
    machineHardwareConfiguration: true,
    temperatureOffset: 3,
    ntcBrewBeta: ownBeta,
  });
  await picker(page).selectOption(max.id);
  await keepValues(page).click();

  expect(await save(page, machine)).toMatchObject({
    temperatureOffset: '3',
    ntcBrewBeta: String(max.settings.ntcBrewBeta),
  });
});
