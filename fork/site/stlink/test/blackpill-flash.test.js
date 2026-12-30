// The browser ST-Link flasher (blackpill-flash.js) against a simulated ST-Link and STM32F411 (mock-stlink.js).
// Run: node --test "fork/site/stlink/test/*.test.js"
import { test } from 'node:test';
import assert from 'node:assert/strict';

import {
  BOOTLOADER_ADDRESS,
  SLOT_A_ADDRESS,
  FlashError,
  checkImages,
  flashBlackPill,
  openStlink,
  closeStlink,
} from '../blackpill-flash.js';
import { MockStlinkDevice, SimulatedF411 } from './mock-stlink.js';

const FLASH_BASE = 0x08000000;

function putWord(bytes, offset, value) {
  new DataView(bytes.buffer, bytes.byteOffset).setUint32(offset, value >>> 0, true);
}

// Images shaped like the release files: the bootloader fills sector 0 and ends with its "GMBL" info words; slot A is a
// 512-byte header ("GMS1", slot 0, the image's size) and an image whose vector table points into slot A.
function makeImages(slotImageBytes = 150001) {
  const bootloader = new Uint8Array(0x4000);
  for (let i = 0; i < bootloader.length; i++) bootloader[i] = (i * 7 + 3) & 0xff;
  bootloader.fill(0xff, 0x2000, 0x3ff0); // erased stretches are skipped by the writer and still verified
  putWord(bootloader, 0, 0x20020000);
  putWord(bootloader, 4, 0x08000041);
  putWord(bootloader, 0x3ff0, 0x4c424d47);
  putWord(bootloader, 0x3ff4, 3);

  const slotA = new Uint8Array(512 + slotImageBytes);
  for (let i = 0; i < slotA.length; i++) slotA[i] = (i * 13 + 5) & 0xff;
  putWord(slotA, 0, 0x31534d47);
  putWord(slotA, 4, 1);
  putWord(slotA, 12, slotImageBytes);
  putWord(slotA, 36, 0);
  putWord(slotA, 512, 0x20020000);
  putWord(slotA, 516, 0x0801dc09);
  return { bootloader, slotA };
}

async function run(chipOptions = {}, images = makeImages()) {
  const chip = new SimulatedF411(chipOptions);
  const device = new MockStlinkDevice(chip);
  const steps = [];
  const lines = [];
  const stlink = await openStlink(device, line => lines.push(line));
  let error = null;
  try {
    await flashBlackPill(stlink, images, { step: s => steps.push(s), log: l => lines.push(l) });
  } catch (e) {
    error = e;
  }
  await closeStlink(stlink);
  return { chip, device, steps, lines, error, images };
}

function flashAt(chip, address, length) {
  return chip.flash.subarray(address - FLASH_BASE, address - FLASH_BASE + length);
}

test('writes both images, erases the rest, verifies, and starts the firmware', async () => {
  const { chip, device, steps, lines, error, images } = await run();
  assert.equal(error, null);
  assert.equal(chip.massErases, 1);
  assert.deepEqual(flashAt(chip, BOOTLOADER_ADDRESS, images.bootloader.length), images.bootloader);
  assert.deepEqual(flashAt(chip, SLOT_A_ADDRESS, images.slotA.length), images.slotA);
  // The odd length was padded with erased bytes, and everything past slot A is erased (Gaggiuino is gone).
  const after = SLOT_A_ADDRESS - FLASH_BASE + images.slotA.length;
  assert.ok(chip.flash.subarray(after).every(b => b === 0xff));
  assert.equal(chip.locked, true);
  assert.equal(chip.halted, false);
  assert.equal(chip.runningFirmware, true);
  assert.equal(chip.demcr, 0);
  assert.ok(chip.apb1fz & (1 << 12), 'the independent watchdog is frozen while the core is halted');
  assert.equal(device.mode, 1, 'the ST-Link left debug mode');
  assert.deepEqual(steps, [
    'Checking the chip',
    'Erasing the whole chip',
    'Writing the bootloader',
    'Writing the controller (slot A)',
    'Reading back the bootloader',
    'Reading back the controller',
    'Starting the new firmware',
  ]);
  assert.ok(lines.some(l => l.includes('STM32F411') && l.includes('512 KB')));
  assert.ok(lines.some(l => l.startsWith('Slot A verified')));
});

test('a fault status on the reset write is not taken for a failure', async () => {
  // A real ST-Link may report an SWD fault for the write that resets the chip, as the reset cuts the transfer short.
  const { chip, error } = await run({ resetWriteStatus: 0x14 });
  assert.equal(error, null);
  assert.equal(chip.resets, 2);
  assert.equal(chip.runningFirmware, true);
});

test('a byte that comes out wrong fails the read-back and names its address', async () => {
  const bad = SLOT_A_ADDRESS + 0x1234;
  const { error } = await run({ corruptAt: bad });
  assert.ok(error instanceof FlashError);
  assert.match(error.message, /Read-back FAILED: 1 bytes differ, the first at 0x08005234/);
});

test('an STM32F401 is refused before anything is erased', async () => {
  const { chip, error } = await run({ devId: 0x423 });
  assert.match(error.message, /STM32F401/);
  assert.equal(chip.massErases, 0);
  assert.equal(chip.flash[0], 7);
});

test('another chip is refused before anything is erased', async () => {
  const { chip, error } = await run({ devId: 0x413 });
  assert.match(error.message, /not an STM32F411 \(device ID 0x413\)/);
  assert.equal(chip.massErases, 0);
});

test('a 256 KB STM32F411 is refused', async () => {
  const { chip, error } = await run({ flashKb: 256 });
  assert.match(error.message, /256 KB/);
  assert.equal(chip.massErases, 0);
});

test('read protection is refused before anything is erased', async () => {
  const { chip, error } = await run({ optcr: 0x0fffbbed });
  assert.match(error.message, /read-protected \(RDP 0xBB\)/);
  assert.equal(chip.massErases, 0);
});

test('write protection is refused before anything is erased', async () => {
  const { chip, error } = await run({ optcr: 0x0ffeaaed });
  assert.match(error.message, /write-protected/);
  assert.equal(chip.massErases, 0);
});

test('a low supply voltage is refused before the chip is touched', async () => {
  const { chip, error } = await run({ voltage: 1.2 });
  assert.match(error.message, /1\.20 V/);
  assert.equal(chip.resets, 0);
  assert.equal(chip.massErases, 0);
});

test('a flash error during the write stops the run', async () => {
  const chip = new SimulatedF411();
  const original = chip.programWord.bind(chip);
  let words = 0;
  chip.programWord = (address, value) => {
    if (++words === 300) chip.sr |= 1 << 6; // PGPERR
    else original(address, value);
  };
  const stlink = await openStlink(new MockStlinkDevice(chip));
  await assert.rejects(flashBlackPill(stlink, makeImages()), /flash reported an error after writing the block at 0x08000400 \(FLASH_SR 0x00000040\)/);
});

// The page tells the user that the chip was erased only once `erasing` has been called.
async function runCountingErases(chip) {
  let erasing = 0;
  const stlink = await openStlink(new MockStlinkDevice(chip));
  let error = null;
  try {
    await flashBlackPill(stlink, makeImages(), {
      erasing: () => {
        assert.equal(chip.massErases, 0, 'reported before the erase starts');
        erasing++;
      },
    });
  } catch (e) {
    error = e;
  }
  return { error, erasing };
}

test('a failure before the erase is not reported as an erased chip', async () => {
  const locked = new SimulatedF411();
  Object.defineProperty(locked, 'locked', { get: () => true, set: () => {} });
  const unlock = await runCountingErases(locked);
  assert.match(unlock.error.message, /did not unlock/);
  assert.equal(unlock.erasing, 0);
  assert.equal(locked.massErases, 0);

  const stuck = new SimulatedF411();
  Object.defineProperty(stuck, 'sr', { get: () => 1 << 4, set: () => {} }); // WRPERR that does not clear
  const status = await runCountingErases(stuck);
  assert.match(status.error.message, /after clearing its status/);
  assert.equal(status.erasing, 0);
  assert.equal(stuck.massErases, 0);
});

test('a failure after the erase has started is reported as an erased chip', async () => {
  const chip = new SimulatedF411();
  chip.programWord = () => {
    chip.sr |= 1 << 6; // PGPERR
  };
  const { error, erasing } = await runCountingErases(chip);
  assert.match(error.message, /flash reported an error/);
  assert.equal(erasing, 1);
  assert.equal(chip.massErases, 1);
});

test('the image checks refuse wrong, swapped and incomplete files', () => {
  const good = makeImages();
  assert.doesNotThrow(() => checkImages(good));
  assert.throws(() => checkImages({ bootloader: good.slotA, slotA: good.bootloader }), /bootloader file has/);
  assert.throws(() => checkImages({ ...good, slotA: good.slotA.subarray(0, 100000) }), /not as long as its header/);

  const noMagic = good.bootloader.slice();
  putWord(noMagic, 0x3ff0, 0);
  assert.throws(() => checkImages({ ...good, bootloader: noMagic }), /GMBL/);

  const slotB = good.slotA.slice();
  putWord(slotB, 36, 1);
  assert.throws(() => checkImages({ ...good, slotA: slotB }), /slot B/);

  const badVector = good.slotA.slice();
  putWord(badVector, 516, 0x08000041);
  assert.throws(() => checkImages({ ...good, slotA: badVector }), /reset vector 0x08000041/);

  const tooBig = makeImages(0x3c000);
  assert.throws(() => checkImages(tooBig), /at most 245760/);
  assert.throws(() => checkImages({ bootloader: good.bootloader }), /Both files/);
});
