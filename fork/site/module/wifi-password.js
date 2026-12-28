// "Show the Wi-Fi password" on the module card of the flash page (fork/site/flash.md).

import { readAccessPoint } from './module-log.js';
import { wifiQrSvg } from './wifi-qr.js';

const $ = id => document.getElementById(id);
const ui = {
  unsupported: $('wfp-unsupported'),
  start: $('wfp-start'),
  status: $('wfp-status'),
  found: $('wfp-found'),
  ssid: $('wfp-ssid'),
  password: $('wfp-password'),
  copy: $('wfp-copy'),
  qr: $('wfp-qr'),
};

const MESSAGES = {
  joined: 'The module is on your home Wi-Fi: open http://gaggimate.local/.',
  timeout: 'The log does not show the Wi-Fi. Try again.',
  silent: 'The module sent nothing. On a two-port board, use the port marked COM or UART.',
};

function showStatus(text) {
  ui.status.textContent = text;
}

function explainError(error) {
  if (error?.name === 'NotFoundError') return 'No port was chosen.';
  if (error?.name === 'NetworkError' || error?.name === 'InvalidStateError') {
    return 'The port cannot be used. Close the flasher and other programs that use it, replug the module and try again.';
  }
  return `Stopped: ${error?.message ?? error}`;
}

async function start() {
  ui.start.disabled = true;
  ui.found.hidden = true;
  ui.password.textContent = '';
  ui.qr.replaceChildren();
  showStatus('');
  try {
    const port = await navigator.serial.requestPort();
    showStatus('Restarting the module and reading its log. This takes up to a minute.');
    const outcome = await readAccessPoint(port);
    if (outcome.kind === 'password') {
      ui.ssid.textContent = outcome.ssid;
      ui.password.textContent = outcome.password;
      ui.copy.textContent = 'Copy';
      ui.qr.innerHTML = wifiQrSvg(outcome.ssid, outcome.password);
      ui.found.hidden = false;
      showStatus('');
    } else if (outcome.kind === 'open') {
      showStatus(`The Wi-Fi ${outcome.ssid} has no password.`);
    } else {
      showStatus(MESSAGES[outcome.kind]);
    }
  } catch (error) {
    showStatus(explainError(error));
  } finally {
    ui.start.disabled = false;
  }
}

async function copy() {
  try {
    await navigator.clipboard.writeText(ui.password.textContent);
    ui.copy.textContent = 'Copied';
  } catch {
    globalThis.getSelection().selectAllChildren(ui.password);
  }
}

if ('serial' in navigator) {
  ui.start.addEventListener('click', start);
  ui.copy.addEventListener('click', copy);
} else {
  ui.unsupported.hidden = false;
  ui.start.hidden = true;
}
