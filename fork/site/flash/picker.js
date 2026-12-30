// The flash page's channel and version pickers. Both cards take the version from here: the module's install button by
// its manifest, the BlackPill's flasher (../stlink/flasher.js) through onVersion().

import { CHANNELS, loadVersions, manifestPath, versionsIn } from './versions.js';

const $ = id => document.getElementById(id);
const ui = {
  channels: [...document.querySelectorAll('input[name="fw-channel"]')],
  version: $('fw-version'),
  about: $('fw-about'),
  latest: $('fw-latest'),
  published: $('fw-published'),
  testNote: $('fw-test-note'),
  none: $('fw-none'),
  tag: $('mod-tag'),
  unplugged: $('unplugged'),
  install: $('mod-install'),
  installButton: $('mod-install-button'),
};

let versions = null;
let current = null;
const listeners = [];

/** Calls `listener` with the picked version (null when the site has none), once the list is there and after every change. */
export function onVersion(listener) {
  listeners.push(listener);
  if (versions) listener(current);
}

function updateInstall() {
  ui.installButton.disabled = current === null || !ui.unplugged.checked;
}

function pick() {
  current = versions.find(version => version.tag === ui.version.value) ?? null;
  ui.about.hidden = current === null;
  ui.tag.hidden = current === null;
  if (current) {
    ui.latest.hidden = current !== versionsIn(versions, 'release')[0];
    ui.published.textContent = `Published ${current.date}`;
    ui.testNote.hidden = !current.test;
    ui.tag.textContent = current.tag;
    ui.install.setAttribute('manifest', manifestPath(current));
  }
  updateInstall();
  for (const listener of listeners) listener(current);
}

function showChannel() {
  const channel = ui.channels.find(input => input.checked).value;
  ui.version.replaceChildren(
    ...versionsIn(versions, channel).map(version => new Option(version.tag, version.tag)),
  );
  pick();
}

function show(loaded) {
  versions = loaded;
  const first = CHANNELS.find(channel => versionsIn(versions, channel).length > 0) ?? CHANNELS[0];
  for (const input of ui.channels) {
    input.disabled = versionsIn(versions, input.value).length === 0;
    input.checked = input.value === first;
  }
  ui.version.disabled = versions.length === 0;
  ui.none.hidden = versions.length > 0;
  showChannel();
}

for (const input of ui.channels) input.addEventListener('change', showChannel);
ui.unplugged.addEventListener('change', updateInstall);
ui.version.addEventListener('change', pick);
// Not awaited at the top level: the flasher imports this file and takes files from the PC meanwhile.
loadVersions().then(show, () => show([]));
