// The flash page's version list: firmware/versions.json, which fork/scripts/release/site_firmware.py writes with the
// files. Each entry is { tag, date, test }, newest first.

export const CHANNELS = ['release', 'test'];

export function versionsIn(versions, channel) {
  return versions.filter(version => version.test === (channel === 'test'));
}

export function labelOf({ tag, date }) {
  return `${tag} (${date})`;
}

// A tag's characters are all safe in a URL (install by tag asks the same), so a path needs no escaping.
export const manifestPath = ({ tag }) => `firmware/${tag}/manifest.json`;
export const bootloaderPath = ({ tag }) => `firmware/${tag}/controller-stm32-blackpill-bootloader.bin`;
export const slotAPath = ({ tag }) => `firmware/${tag}/controller-stm32-blackpill-slot-a.bin`;

export async function loadVersions() {
  const response = await fetch('firmware/versions.json', { cache: 'no-cache' });
  if (!response.ok) throw new Error(`HTTP ${response.status}`);
  return (await response.json()).versions;
}
