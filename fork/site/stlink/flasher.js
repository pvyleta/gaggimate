// The page side of the browser ST-Link flasher (fork/site/blackpill.md): picks the files, asks for the ST-Link, runs
// blackpill-flash.js and shows its steps, progress and log.

import { USB_FILTERS, FlashError, checkImages, closeStlink, flashBlackPill, openStlink } from './blackpill-flash.js';

const $ = id => document.getElementById(id);
const ui = {
  root: $('stf'),
  unsupported: $('stf-unsupported'),
  form: $('stf-form'),
  unplugged: $('stf-unplugged'),
  siteChoice: $('stf-src-site'),
  siteLabel: $('stf-src-site-label'),
  localChoice: $('stf-src-local'),
  bootloaderFile: $('stf-file-bootloader'),
  slotAFile: $('stf-file-slot-a'),
  start: $('stf-start'),
  steps: $('stf-steps'),
  bar: $('stf-bar'),
  result: $('stf-result'),
  log: $('stf-log'),
};

let siteRelease = null;
let busy = false;

function log(line) {
  ui.log.textContent += line + '\n';
  ui.log.scrollTop = ui.log.scrollHeight;
}

function showResult(ok, html) {
  ui.result.hidden = false;
  ui.result.className = ok ? 'stf-ok' : 'stf-fail';
  ui.result.innerHTML = html;
}

function setStep(name) {
  for (const li of ui.steps.querySelectorAll('li.stf-now')) {
    li.className = 'stf-done';
  }
  const li = document.createElement('li');
  li.textContent = name;
  li.className = 'stf-now';
  ui.steps.appendChild(li);
  ui.bar.value = 0;
  log(`-- ${name}`);
}

function updateStart() {
  const filesReady = ui.localChoice.checked
    ? ui.bootloaderFile.files.length === 1 && ui.slotAFile.files.length === 1
    : siteRelease !== null;
  ui.start.disabled = busy || !ui.unplugged.checked || !filesReady;
}

async function fetchBytes(url) {
  const response = await fetch(url, { cache: 'no-cache' });
  if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`);
  return new Uint8Array(await response.arrayBuffer());
}

async function loadSiteRelease() {
  try {
    const response = await fetch('firmware/blackpill.json', { cache: 'no-cache' });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    siteRelease = await response.json();
    ui.siteLabel.textContent = `The BlackPill files of release ${siteRelease.version}, from this site`;
  } catch {
    siteRelease = null;
    ui.siteChoice.disabled = true;
    ui.localChoice.checked = true;
    ui.siteLabel.textContent = 'This site has no copy of the release files: choose them below';
  }
  updateStart();
}

async function readImages() {
  if (ui.localChoice.checked) {
    const [bootloader, slotA] = await Promise.all(
      [ui.bootloaderFile.files[0], ui.slotAFile.files[0]].map(async f => new Uint8Array(await f.arrayBuffer())),
    );
    log(`Files from this PC: ${ui.bootloaderFile.files[0].name}, ${ui.slotAFile.files[0].name}`);
    return { bootloader, slotA };
  }
  const [bootloader, slotA] = await Promise.all([
    fetchBytes(`firmware/${siteRelease.bootloader}`),
    fetchBytes(`firmware/${siteRelease.slotA}`),
  ]);
  log(`Release ${siteRelease.version}: ${siteRelease.bootloader}, ${siteRelease.slotA}`);
  return { bootloader, slotA };
}

// Turns the browser's USB errors into what to do about them.
function explainUsbError(error) {
  const text = String(error?.message ?? error);
  if (/Access denied|SecurityError/i.test(text)) {
    return (
      'The browser may not open the ST-Link. On Windows it needs the WinUSB driver (Zadig, as in the guide), and ' +
      'OpenOCD or another program must not be using it. On Linux, your user needs access to the device (udev rule).'
    );
  }
  if (/claim interface|in use|busy/i.test(text)) {
    return 'Another program (OpenOCD, STM32CubeProgrammer, another tab) is using the ST-Link: close it and try again.';
  }
  if (/disconnected|Device unavailable|transfer error|NetworkError/i.test(text)) {
    return 'The ST-Link stopped answering: check its USB cable and the four SWD wires, replug it, and try again.';
  }
  return null;
}

async function start() {
  if (busy) return;
  busy = true;
  updateStart();
  ui.result.hidden = true;
  ui.steps.textContent = '';
  ui.log.textContent = '';
  let erased = false;
  let verified = false;
  let stlink = null;
  let device = null;
  try {
    const images = await readImages();
    checkImages(images);
    device = await navigator.usb.requestDevice({ filters: USB_FILTERS });
    stlink = await openStlink(device, log);
    await flashBlackPill(stlink, images, {
      log,
      progress: f => {
        ui.bar.value = f;
      },
      step: name => {
        if (name.startsWith('Erasing')) erased = true;
        if (name.startsWith('Starting')) verified = true;
        setStep(name);
      },
    });
    for (const li of ui.steps.querySelectorAll('li.stf-now')) li.className = 'stf-done';
    ui.bar.value = 1;
    showResult(
      true,
      '<strong>Done: both files written and every byte read back and matched.</strong> Unplug the ST-Link from the PC, ' +
        'then remove its wires from the BlackPill, and go on with step 2 of the guide.',
    );
  } catch (error) {
    for (const li of ui.steps.querySelectorAll('li.stf-now')) li.className = 'stf-failed';
    if (error?.name === 'NotFoundError') {
      log('No ST-Link was chosen.');
      showResult(false, 'No ST-Link was chosen. Plug it in and press the button again.');
    } else {
      log(`ERROR: ${error?.message ?? error}`);
      const hint = error instanceof FlashError ? null : explainUsbError(error);
      showResult(
        false,
        `<strong>Stopped: ${escapeHtml(error?.message ?? String(error))}</strong>` +
          (hint ? `<br>${escapeHtml(hint)}` : '') +
          (verified
            ? '<br>Both files were written and every byte read back and matched: only the final reset failed. Unplug ' +
              'the ST-Link from the PC and plug it back in to start the new firmware, or simply go on with step 2.'
            : erased
            ? '<br>The chip was already erased, so the BlackPill will not start until a flash completes. That is ' +
              'safe with the machine unplugged: fix the cause and run this again, or use the OpenOCD line in the guide.'
            : '<br>Nothing on the BlackPill was changed.'),
      );
    }
  } finally {
    if (stlink) {
      try {
        await closeStlink(stlink);
      } catch {
        // The device may be gone already; nothing more to tidy up.
      }
    } else if (device?.opened) {
      await device.close().catch(() => {});
    }
    busy = false;
    updateStart();
  }
}

function escapeHtml(text) {
  return text.replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
}

if (!('usb' in navigator)) {
  ui.unsupported.hidden = false;
  ui.form.hidden = true;
} else {
  for (const el of [ui.unplugged, ui.siteChoice, ui.localChoice, ui.bootloaderFile, ui.slotAFile]) {
    el.addEventListener('change', updateStart);
  }
  ui.start.addEventListener('click', start);
  window.addEventListener('beforeunload', event => {
    if (busy) event.preventDefault();
  });
  loadSiteRelease();
}
