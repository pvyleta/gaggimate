// The flash page's channel and version pickers. Both cards take the version from here: the module's install button by
// its manifest, the BlackPill's flasher (../stlink/flasher.js) through onVersion().

import { CHANNELS, labelOf, loadVersions, manifestPath, versionsIn } from './versions.js';

const $ = id => document.getElementById(id);
const ui = {
  channel: $('fw-channel'),
  version: $('fw-version'),
  testNote: $('fw-test-note'),
  none: $('fw-none'),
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

function pick() {
  current = versions.find(version => version.tag === ui.version.value) ?? null;
  if (current) ui.install.setAttribute('manifest', manifestPath(current));
  ui.installButton.disabled = current === null;
  for (const listener of listeners) listener(current);
}

function showChannel() {
  const channel = ui.channel.value;
  ui.version.replaceChildren(
    ...versionsIn(versions, channel).map(version => new Option(labelOf(version), version.tag)),
  );
  ui.testNote.hidden = channel !== 'test';
  pick();
}

function show(loaded) {
  versions = loaded;
  for (const option of ui.channel.options) {
    option.disabled = versionsIn(versions, option.value).length === 0;
  }
  ui.channel.value = CHANNELS.find(channel => versionsIn(versions, channel).length > 0) ?? CHANNELS[0];
  ui.channel.disabled = versions.length === 0;
  ui.version.disabled = versions.length === 0;
  ui.none.hidden = versions.length > 0;
  showChannel();
}

ui.channel.addEventListener('change', showChannel);
ui.version.addEventListener('change', pick);
// Not awaited at the top level: the flasher imports this file and takes files from the PC meanwhile.
loadVersions().then(show, () => show([]));
