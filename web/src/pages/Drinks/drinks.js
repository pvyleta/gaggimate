// The drinks the module keeps (#381). The limits and the Auto icon follow fork/display/Drinks.h, which the module
// checks again on save.
import iconData from './drinkIcons.json' with { type: 'json' };

export const MAX_DRINKS = 16;
export const MAX_NAME_LENGTH = 24;
export const MIN_WEIGHT_G = 5;
export const MAX_WEIGHT_G = 500;
export const MIN_STEAM_TIMEOUT_MIN = 1;
export const MAX_STEAM_TIMEOUT_MIN = 30;
export const DEFAULT_STEAM_TIMEOUT_MIN = 10;
export const ESPRESSO_MAX_WEIGHT_G = 50;

// SVG bodies by icon name, in the builder's order. 'auto' is not among them: it resolves through iconFor().
export const ICONS = iconData.icons;
export const ICON_NAMES = Object.keys(ICONS);
// The mark of a drink that steams afterwards, viewBox 0 0 24 24.
export const STEAM_ICON = iconData.steam;

// The weight a profile's brew ends at: the last weight or ratio stop, as Profile::getTotalVolume() reads it. 0 when
// the profile has no weight end.
export function profileWeight(profile) {
  let weight = 0;
  for (const phase of profile?.phases ?? []) {
    for (const target of phase.targets ?? []) {
      if (target.type === 'volumetric') weight = target.value;
      else if (target.type === 'ratio' && profile.dose > 0) weight = target.value * profile.dose;
    }
  }
  return weight > 0 ? weight : 0;
}

// The drink's weight as the machine stops at it: its own, else its profile's end; 0 when neither has one.
export function drinkWeight(drink, profile) {
  return drink.weight > 0 ? drink.weight : profileWeight(profile);
}

// The icon the machine shows: the chosen one, or for Auto the cappuccino cup with steam afterwards, else the espresso
// cup under 50 g and the lungo glass from 50 g.
export function iconFor(drink, profile) {
  if (drink.icon && drink.icon !== 'auto' && ICONS[drink.icon]) return drink.icon;
  if (drink.after === 'steam') return 'cappuccino';
  return drinkWeight(drink, profile) >= ESPRESSO_MAX_WEIGHT_G ? 'lungo' : 'espresso';
}

// The first id of the form dN that the list does not use.
export function nextDrinkId(list) {
  const used = new Set(list.map(d => d.id));
  let n = 1;
  while (used.has(`d${n}`)) n++;
  return `d${n}`;
}

export function newDrink(list, profileId) {
  return {
    id: nextDrinkId(list),
    name: 'New drink',
    icon: 'auto',
    profile: profileId ?? '',
    weight: 0,
    after: 'none',
    steamTimeout: DEFAULT_STEAM_TIMEOUT_MIN,
    grind: false,
  };
}

export function moveDrink(list, from, to) {
  if (from === to || from < 0 || to < 0 || from >= list.length || to >= list.length) return list;
  const next = [...list];
  const [drink] = next.splice(from, 1);
  next.splice(to, 0, drink);
  return next;
}

// What is wrong with one drink, as the module would refuse it; '' when nothing is.
export function drinkError(drink, profileIds) {
  const name = (drink.name ?? '').trim();
  if (!name) return 'name';
  // Characters, as the module counts them.
  if ([...name].length > MAX_NAME_LENGTH) return 'nameLength';
  if (!profileIds.has(drink.profile)) return 'profile';
  const weight = Number(drink.weight);
  if (
    !Number.isFinite(weight) ||
    (weight !== 0 && (weight < MIN_WEIGHT_G || weight > MAX_WEIGHT_G))
  ) {
    return 'weight';
  }
  const timeout = Number(drink.steamTimeout);
  if (
    !Number.isInteger(timeout) ||
    timeout < MIN_STEAM_TIMEOUT_MIN ||
    timeout > MAX_STEAM_TIMEOUT_MIN
  ) {
    return 'steamTimeout';
  }
  return '';
}

// The drink with steam after the shot, or without. The steam timeout is hidden unless steam follows, so leaving steam puts
// back the default for a value that would block the save.
export function withSteam(drink, steam) {
  const timeout = Number(drink.steamTimeout);
  const valid =
    Number.isInteger(timeout) &&
    timeout >= MIN_STEAM_TIMEOUT_MIN &&
    timeout <= MAX_STEAM_TIMEOUT_MIN;
  return {
    ...drink,
    after: steam ? 'steam' : 'none',
    steamTimeout: steam || valid ? drink.steamTimeout : DEFAULT_STEAM_TIMEOUT_MIN,
  };
}

// The list as req:drinks:save sends it: names trimmed, numbers as numbers. rev is the revision of the list the edits
// started from: the module refuses the save when the drinks changed elsewhere since.
export function toSaveRequest(list, rev) {
  return {
    tp: 'req:drinks:save',
    rev,
    drinks: list.map(d => ({
      id: d.id,
      name: d.name.trim(),
      icon: d.icon || 'auto',
      profile: d.profile,
      weight: Number(d.weight) || 0,
      after: d.after === 'steam' ? 'steam' : 'none',
      steamTimeout: Number(d.steamTimeout),
      grind: !!d.grind,
    })),
  };
}
