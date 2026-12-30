export const DEFAULT_HEATER_WATTAGE = 1360;
export const MIN_HEATER_WATTAGE = 300;
export const MAX_HEATER_WATTAGE = 1500;

export function normalizeHeaterWattage(value) {
  if (value === undefined) return undefined;
  if (!Number.isInteger(value) || value < MIN_HEATER_WATTAGE || value > MAX_HEATER_WATTAGE) {
    throw new Error('Invalid heater wattage.');
  }
  return value;
}

export function heaterWattageFromSelection(selection, profiles = []) {
  const profile = selection?.settings
    ? selection
    : profiles.find(candidate => candidate.id === selection?.id) || selection;
  try {
    return normalizeHeaterWattage(profile?.heaterWattage);
  } catch {
    return undefined;
  }
}
