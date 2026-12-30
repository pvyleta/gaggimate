import { test, expect, MODE } from './machine.js';

// Someone pulls a shot at the machine or from another tab.
export const SHOT = { a: 1, s: 'infusion', l: 'Preinfusion' };

export const stopButton = page => page.getByRole('button', { name: 'Stop', exact: true });

export const started = machine =>
  expect.poll(() => machine.sent('req:process:activate').length, 'starts').toBe(1);

// The card of a tool. Its title is not shown on a phone, so it is found by a text in it.
export const cardWith = (page, text) => page.locator('.card', { hasText: text });

// A run leaves the machine as it found it: on the profile that was selected, without the tool's own.
export async function expectProfileRestored(machine) {
  await expect.poll(() => machine.profiles.map(p => p.id)).toEqual(['classic', 'nine-bar']);
  expect(machine.status.puid).toBe('classic');
}

const KEEP_OPEN = 'Keep this page open until it ends.';

const modes = machine => machine.sent('req:change-mode').map(r => r.mode);

// What the tools on the Calibration tab that run the pump have in common. A tool is
//   open(page)      shows it, ready to start;
//   card            a text that only its card has;
//   start, restart  the names of its start button, the first time and after a run that did not work out;
//   profileId       the profile its run saves and selects;
//   stopped         what it says after a Stop;
//   fromSteam       set for a tool that starts in Steam mode too;
//   shot            the file of a complete run, for a tool that reads its run from the shot history.
export function testPumpTool(
  name,
  { open, card, start, restart, profileId, stopped, fromSteam = false, shot },
) {
  test.describe(name, () => {
    const button = (page, name) => page.getByRole('button', { name, exact: true });
    const says = (page, text) =>
      expect(cardWith(page, card).getByText(text).filter({ visible: true }).first()).toBeVisible({
        // The longest a run takes to give up: the wait for Brew mode and its profile.
        timeout: 10_000,
      });

    test('Stop ends the run and puts the machine in Standby', async ({ page, machine }) => {
      await open(page);
      await button(page, start).click();
      await expect(stopButton(page)).toBeVisible();
      await started(machine);
      expect(machine.status.puid).toBe(profileId);
      await says(page, KEEP_OPEN);

      await stopButton(page).click();
      await says(page, stopped);
      await expect(page.getByText(KEEP_OPEN)).toHaveCount(0);
      await expect(stopButton(page)).toBeHidden();
      expect(machine.sent('req:process:deactivate')).toHaveLength(1);
      expect(modes(machine)).toEqual([MODE.BREW, MODE.STANDBY]);
      await expectProfileRestored(machine);
    });

    for (const [request, error] of [
      ['save', 'Save failed'],
      ['select', 'Profile not found'],
    ]) {
      test(`starts nothing when the machine refuses to ${request} the profile`, async ({
        page,
        machine,
      }) => {
        const answer = machine.handlers[`req:profiles:${request}`];
        machine.handlers[`req:profiles:${request}`] = r =>
          (r.id ?? r.profile.id) === profileId ? { error } : answer(r);
        await open(page);
        await button(page, start).click();

        await says(page, `The machine did not take this run's profile (${error})`);
        await expect(button(page, restart)).toBeEnabled();
        await expect(stopButton(page)).toBeHidden();
        expect(modes(machine)).toEqual([]);
        expect(machine.sent('req:process:activate')).toEqual([]);
        await expectProfileRestored(machine);
      });
    }

    test('a run survives a dropped connection and can still be stopped', async ({
      page,
      machine,
    }) => {
      await open(page);
      await button(page, start).click();
      await started(machine);
      await machine.disconnect();
      await expect(stopButton(page)).toBeVisible();
      machine.reconnect();
      const before = machine.sent('req:profiles:list').length;
      // The page asks for the profiles again once it is back.
      await expect.poll(() => machine.sent('req:profiles:list').length).toBeGreaterThan(before);
      expect(machine.sent('req:process:deactivate')).toEqual([]);

      await stopButton(page).click();
      await says(page, stopped);
      expect(machine.sent('req:process:deactivate')).toHaveLength(1);
      expect(machine.status.m).toBe(MODE.STANDBY);
      await expectProfileRestored(machine);
    });

    test('a Stop without a connection reaches the machine when the page is back', async ({
      page,
      machine,
    }) => {
      await open(page);
      await button(page, start).click();
      await started(machine);
      await machine.disconnect();
      await stopButton(page).click();
      expect(machine.sent('req:process:deactivate')).toEqual([]);

      machine.reconnect();
      await says(page, stopped);
      expect(machine.sent('req:process:deactivate')).toHaveLength(1);
      expect(machine.status.m).toBe(MODE.STANDBY);
      await expectProfileRestored(machine);
    });

    test('a Stop waits for a connection that is gone for long', async ({ page, machine }) => {
      await page.clock.install();
      await open(page);
      await button(page, start).click();
      await started(machine);
      await machine.disconnect();
      await stopButton(page).click();
      await says(page, 'The stop is waiting for the connection.');
      // Longer than the page waits for the end after a Stop.
      await page.clock.fastForward(10_000);
      await expect(stopButton(page)).toBeVisible();
      expect(machine.sent('req:process:deactivate')).toEqual([]);
      expect(machine.status.process.a).toBe(1);

      machine.reconnect();
      await says(page, stopped);
      expect(machine.sent('req:process:deactivate')).toHaveLength(1);
      expect(modes(machine)).toEqual([MODE.BREW, MODE.STANDBY]);
      expect(machine.status.m).toBe(MODE.STANDBY);
      expect(machine.status.process).toBeNull();
      await expectProfileRestored(machine);
    });

    test('a Stop that waited for the connection leaves a later process alone', async ({
      page,
      machine,
    }) => {
      await open(page);
      await button(page, start).click();
      await started(machine);
      await machine.disconnect();
      await stopButton(page).click();
      await says(page, 'The stop is waiting for the connection.');
      machine.report({ process: SHOT });

      machine.reconnect();
      await says(page, 'so this run left it running and did not put the machine in Standby');
      await expectProfileRestored(machine);
      expect(machine.sent('req:process:deactivate')).toEqual([]);
      expect(modes(machine)).toEqual([MODE.BREW]);
      expect(machine.status.process).toEqual(SHOT);
    });

    for (const [reason, status, text] of [
      ['another process runs', { process: SHOT }, 'Another process is running on the machine.'],
      ...(fromSteam
        ? []
        : [
            [
              'the machine is in Steam mode',
              { m: MODE.STEAM, process: { a: 1 } },
              'Leave Steam mode first.',
            ],
          ]),
      [
        'the machine is not ready',
        { sys: { s: 'error', m: 'Boiler too hot', c: 2 } },
        'The machine is not ready.',
      ],
    ]) {
      test(`does not start while ${reason}`, async ({ page, machine }) => {
        await open(page);
        await expect(button(page, start)).toBeEnabled();
        const idle = { m: MODE.BREW, process: null, sys: machine.status.sys };
        machine.report(status);
        await expect(button(page, start)).toBeDisabled();
        await says(page, text);
        // Not this tool's process, so no way to stop it here.
        await expect(stopButton(page)).toBeHidden();

        machine.report(idle);
        await expect(button(page, start)).toBeEnabled();
      });
    }

    test('does not start without a connection', async ({ page, machine }) => {
      await open(page);
      await expect(button(page, start)).toBeEnabled();
      await machine.disconnect();
      await expect(button(page, start)).toBeDisabled();
      await says(page, 'Not connected to the machine');
      machine.reconnect();
      await expect(button(page, start)).toBeEnabled();
    });

    test('leaves a process alone that started just before its own', async ({ page, machine }) => {
      machine.handlers['req:process:activate'] = () => {
        machine.report({ process: SHOT });
        return null;
      };
      await open(page);
      await button(page, start).click();

      await says(page, 'A process started on the machine at the same moment');
      await expectProfileRestored(machine);
      expect(machine.sent('req:process:deactivate')).toEqual([]);
      expect(modes(machine)).toEqual([MODE.BREW]);
      expect(machine.status.process).toEqual(SHOT);
    });

    test('leaves a process alone that follows its own', async ({ page, machine }) => {
      await open(page);
      await button(page, start).click();
      await started(machine);
      machine.report({ process: SHOT });
      if (shot) machine.saveShot(shot);

      await says(page, 'so this run left it running and did not put the machine in Standby');
      await expectProfileRestored(machine);
      expect(machine.sent('req:process:deactivate')).toEqual([]);
      expect(modes(machine)).toEqual([MODE.BREW]);
      expect(machine.status.process).toEqual(SHOT);
    });

    for (const [what, change] of [
      ['mode', { m: MODE.WATER }],
      ['profile', { puid: 'nine-bar' }],
    ]) {
      test(`starts nothing when the ${what} is changed at the machine`, async ({
        page,
        machine,
      }) => {
        const answer = machine.handlers['req:change-mode'];
        machine.handlers['req:change-mode'] = r => {
          answer(r);
          if (r.mode === MODE.BREW) machine.report(change);
          return null;
        };
        await open(page);
        await button(page, start).click();

        await says(page, 'The mode or profile was changed on the machine');
        await expectProfileRestored(machine);
        expect(machine.sent('req:process:activate')).toEqual([]);
        expect(machine.status.m).toBe(MODE.STANDBY);
      });
    }

    // The module reports this hold only once it is in Brew mode.
    test('says so when the boost warm-up holds the start', async ({ page, machine }) => {
      machine.handlers['req:process:activate'] = () => {
        // As the module sends it: the state in one frame, the process in another.
        machine.event({ tp: 'evt:status', gwh: true });
        machine.event({ tp: 'evt:status', process: null });
        return null;
      };
      await open(page);
      await button(page, start).click();
      await says(page, 'The machine is warming up.');
      await expectProfileRestored(machine);
      expect(machine.status.m).toBe(MODE.STANDBY);
    });

    test('gives up when the machine ignores the start', async ({ page, machine }) => {
      await page.clock.install();
      machine.handlers['req:process:activate'] = () => null;
      await open(page);
      await button(page, start).click();
      await started(machine);
      // A start shows in the machine's reports within 10 s.
      await page.clock.fastForward(10_500);
      machine.report();

      await says(page, 'The machine did not start the run.');
      await expect(button(page, restart)).toBeEnabled();
      await expectProfileRestored(machine);
      expect(machine.status.m).toBe(MODE.STANDBY);
    });
  });
}
