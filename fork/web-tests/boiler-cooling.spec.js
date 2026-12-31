import {expect, MODE, test} from './machine.js';
import {cardWith, SHOT, stopButton} from './pump-tool.js';

const CARD = 'Run cold water through the steam wand';
const IDLE = {
    h : 0,
    max : 98,
    s : 0,
    o : false,
    c : 0,
    cs : -1,
    cr : 0,
    cg : 0
};
const RUNNING = {
    ...IDLE,
    c : 2,
    cg : 48
};
const COOLING = {
    a : 1,
    u : 1,
    s : 'brew',
    l : 'Cool',
    e : 0,
    tt : 'time',
    pt : 182000,
    pp : 0
};

const startButton = page => page.getByRole('button', { name: 'Start cooling' });
const card = page => cardWith(page, CARD);

// As the module runs it: Brew mode, then Standby at the end.
const runs = machine =>
    machine.report({m : MODE.BREW, bg : RUNNING, process : COOLING});
const ends = (machine, cr, ct) => machine.report(
    {m : MODE.STANDBY, ct, bg : {...IDLE, cg : 48, cr}, process : null});

async function open(page, machine) {
    machine.handlers['req:cool:cold'] = () => {
        runs(machine);
        return null;
    };
    await page.goto('/settings/calibration');
    await expect(card(page).getByText('93.0 °C')).toBeVisible();
}

test('starts the cooling, leaves its end to the machine and says how it ended',
     async ({
         page,
         machine,
     }) => {
         await open(page, machine);
         await startButton(page).click();
         await expect(stopButton(page)).toBeVisible();
         // No profile of its own, no mode change and no stop: the machine does
         // all of it.
         machine.report({ct : 47});
         await expect(card(page).getByText('47.0 °C')).toBeVisible();
         await expect(stopButton(page)).toBeVisible();
         const commands = machine.requests.map(r => r.tp).filter(
             tp => !/:(list|load|get)$/.test(tp));
         expect(commands.filter(tp => /cool|process|mode|profiles/.test(tp)))
             .toEqual([ 'req:cool:cold' ]);

         ends(machine, 1, 46.5);
         await expect(card(page).getByText('Cooled. Close the wand.'))
             .toBeVisible();
         // Cool enough now.
         await expect(startButton(page)).toBeDisabled();
     });

test(
    'a page opened during the cooling shows it and stops it, and leaving stops nothing',
    async ({
        page,
        machine,
    }) => {
        await open(page, machine);
        await startButton(page).click();
        await expect(stopButton(page)).toBeVisible();
        await page.goto('/profiles');
        await expect(page.getByText('Nine bar').first()).toBeVisible();
        await page.goto('/settings/calibration');
        await expect(stopButton(page)).toBeVisible();
        expect(machine.sent('req:process:deactivate')).toEqual([]);

        machine.handlers['req:process:deactivate'] = () => {
            ends(machine, 5, 70);
            return null;
        };
        await stopButton(page).click();
        await expect(card(page).getByText('Cooling stopped. Close the wand.'))
            .toBeVisible();
        await expect(startButton(page)).toBeEnabled();
    });

for (const [cr, text] of [
         [ 2, 'Stopped, not cooling. Check the wand and the tank.' ],
         [ 3, 'Not cool yet. Check the tank and start again.' ],
         [ 4, 'Cooling stopped, tank low. Close the wand.' ],
]) {
    test(`says: ${text}`, async ({page, machine}) => {
        await open(page, machine);
        await startButton(page).click();
        await expect(stopButton(page)).toBeVisible();
        ends(machine, cr, 60);
        await expect(card(page).getByText(text)).toBeVisible();
        await expect(startButton(page)).toBeEnabled();
    });
}

test('says so when the machine ignores the start', async ({page, machine}) => {
    await page.clock.install();
    await open(page, machine);
    machine.handlers['req:cool:cold'] = () => null;
    await startButton(page).click();
    await expect(startButton(page)).toBeDisabled();
    await page.clock.fastForward(5_500);
    await expect(card(page).getByText('The machine did not start the run.'))
        .toBeVisible();
    await expect(startButton(page)).toBeEnabled();
});

test('the cooling to brew temperature is not shown as this one',
     async ({page, machine}) => {
         await open(page, machine);
         machine.report(
             {ct : 120, bg : {...RUNNING, cg : 93}, process : COOLING});
         await expect(
             card(page).getByText('Another process is running on the machine.'))
             .toBeVisible();
         await expect(stopButton(page)).toBeHidden();
         machine.report(
             {ct : 93, bg : {...IDLE, cr : 1, cg : 93}, process : null});
         await expect(startButton(page)).toBeEnabled();
         await expect(card(page).getByText('Cooled.')).toBeHidden();
     });

for (const [reason, status, text] of [
         [
             'another process runs', {process : SHOT},
             'Another process is running on the machine.'
         ],
         [
             'the machine is in Steam mode', {m : MODE.STEAM},
             'Leave Steam mode first.'
         ],
         [
             'the tank is low', {tlo : false},
             'Fill the tank to cool the boiler.'
         ],
         [
             'the machine is not ready',
             {sys : {s : 'error', m : 'Boiler too hot', c : 2}},
             'The machine is not ready.',
         ],
]) {
    test(`does not start while ${reason}`, async ({page, machine}) => {
        await open(page, machine);
        await expect(startButton(page)).toBeEnabled();
        const idle = {
            m : MODE.BREW,
            process : null,
            tlo : null,
            sys : machine.status.sys
        };
        machine.report(status);
        await expect(startButton(page)).toBeDisabled();
        await expect(card(page).getByText(text)).toBeVisible();
        await expect(stopButton(page)).toBeHidden();
        machine.report(idle);
        await expect(startButton(page)).toBeEnabled();
    });
}

test('is not offered by a firmware that cannot cool this far',
     async ({page, machine}) => {
         const {cg : _, ...older} = IDLE;
         machine.status.bg = older;
         await page.goto('/settings/calibration');
         await expect(page.getByRole('button', {
             name : 'Start tube fill'
         })).toBeVisible();
         await expect(startButton(page)).toHaveCount(0);
     });
