import assert from 'node:assert/strict';
import test from 'node:test';
import {
  DEFAULT_STEAM_TIMEOUT_MIN,
  ICON_NAMES,
  drinkError,
  iconFor,
  moveDrink,
  newDrink,
  nextDrinkId,
  profileWeight,
  toSaveRequest,
  withAfter,
} from '../src/pages/Drinks/drinks.js';

const byWeight = weight => ({ phases: [{ targets: [{ type: 'volumetric', value: weight }] }] });
const profiles = new Set(['p1', 'p2']);
const drink = over => ({ ...newDrink([], 'p1'), name: 'Espresso', ...over });

test('the profile weight is its last weight or ratio stop', () => {
  assert.equal(profileWeight(byWeight(36)), 36);
  assert.equal(
    profileWeight({ dose: 18, phases: [{ targets: [{ type: 'ratio', value: 2 }] }] }),
    36,
  );
  assert.equal(profileWeight({ phases: [{ targets: [{ type: 'pressure', value: 9 }] }] }), 0);
  assert.equal(profileWeight(undefined), 0);
});

test('Auto picks the icon as the machine does', () => {
  assert.equal(iconFor(drink({ weight: 36 }), byWeight(100)), 'espresso');
  assert.equal(iconFor(drink({ weight: 50 })), 'lungo');
  assert.equal(iconFor(drink({ weight: 0 }), byWeight(110)), 'lungo');
  assert.equal(iconFor(drink({ weight: 0 })), 'espresso');
  assert.equal(iconFor(drink({ weight: 200, after: 'steam' })), 'cappuccino');
  assert.equal(iconFor(drink({ icon: 'mug', after: 'steam' })), 'mug');
  assert.equal(iconFor(drink({ icon: 'unknown' })), 'espresso');
});

test('the icons are the ten the machine has', () => {
  assert.deepEqual(ICON_NAMES, [
    'espresso',
    'cup',
    'lungo',
    'latte',
    'cappuccino',
    'cortado',
    'mug',
    'takeaway',
    'americano',
    'bean',
  ]);
});

test('a new drink takes the first free id', () => {
  assert.equal(nextDrinkId([]), 'd1');
  assert.equal(nextDrinkId([{ id: 'd1' }, { id: 'd3' }]), 'd2');
});

test('moving a drink reorders the list', () => {
  const list = ['a', 'b', 'c'];
  assert.deepEqual(moveDrink(list, 2, 0), ['c', 'a', 'b']);
  assert.deepEqual(moveDrink(list, 0, 2), ['b', 'c', 'a']);
  assert.equal(moveDrink(list, 1, 5), list);
});

test('a drink is refused for what the module refuses', () => {
  assert.equal(drinkError(drink({}), profiles), '');
  assert.equal(drinkError(drink({ name: '  ' }), profiles), 'name');
  assert.equal(drinkError(drink({ name: 'x'.repeat(25) }), profiles), 'nameLength');
  assert.equal(drinkError(drink({ name: 'é'.repeat(24) }), profiles), ''); // characters, not bytes
  assert.equal(drinkError(drink({ name: 'č'.repeat(25) }), profiles), 'nameLength');
  assert.equal(drinkError(drink({ profile: 'gone' }), profiles), 'profile');
  assert.equal(drinkError(drink({ weight: 4 }), profiles), 'weight');
  assert.equal(drinkError(drink({ weight: 501 }), profiles), 'weight');
  assert.equal(drinkError(drink({ weight: 36 }), profiles), '');
  assert.equal(drinkError(drink({ steamTimeout: 0 }), profiles), 'steamTimeout');
  assert.equal(drinkError(drink({ steamTimeout: 31 }), profiles), 'steamTimeout');
});

test('the save request sends trimmed names and numbers', () => {
  const req = toSaveRequest([drink({ name: ' Lungo ', weight: '110', steamTimeout: '7' })]);
  assert.equal(req.tp, 'req:drinks:save');
  assert.deepEqual(req.drinks[0], {
    id: 'd1',
    name: 'Lungo',
    icon: 'auto',
    profile: 'p1',
    weight: 110,
    after: 'none',
    steamTimeout: 7,
    grind: false,
  });
  assert.equal(toSaveRequest([drink({ grind: true })]).drinks[0].grind, true);
  assert.equal(toSaveRequest([drink()], 1234).rev, 1234); // the list the edits started from
});

test('leaving steam puts back a steam timeout that would block the save', () => {
  assert.equal(
    withAfter(drink({ after: 'steam', steamTimeout: 0 }), 'none').steamTimeout,
    DEFAULT_STEAM_TIMEOUT_MIN,
  );
  assert.equal(
    drinkError(withAfter(drink({ after: 'steam', steamTimeout: 99 }), 'standby'), profiles),
    '',
  );
  assert.equal(withAfter(drink({ after: 'steam', steamTimeout: 12 }), 'none').steamTimeout, 12);
  assert.equal(withAfter(drink({ steamTimeout: 0 }), 'steam').steamTimeout, 0); // shown, so the user fixes it
});
