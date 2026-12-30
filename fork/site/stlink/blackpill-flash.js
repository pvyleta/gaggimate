// Flashes the fork's two release files onto the STM32F411 BlackPill of a Gaggiuino PCB v3 over an ST-Link, from the
// browser (WebUSB). It does what the install guide's OpenOCD line does: mass erase, the bootloader at 0x08000000, slot A
// at 0x08004000, a read-back of every byte, reset.
//
// The ST-Link's USB protocol comes from webstlink (./webstlink/, MIT). The STM32F4 flash steps are written here from
// ST's reference manual RM0383 (STM32F411), sections 3.5 to 3.8, after the same steps in pystlink's stm32fs.py, and
// check more than those do: the chip's ID, read protection and write protection before the erase, every flash error
// bit, that the writer routine wrote every byte, and the whole image again after the write.
//
// Nothing here touches the DOM: flasher.js is the page, and test/ runs this file against a simulated ST-Link and chip.

import { Connector, filters } from './webstlink/stlinkusb.js';
import Stlink from './webstlink/stlinkv2.js';
import { Warning } from './webstlink/stlinkex.js';

export const USB_FILTERS = filters;

export const FLASH_BASE = 0x08000000;
export const BOOTLOADER_ADDRESS = 0x08000000;
export const BOOTLOADER_SIZE = 0x4000; // sector 0
export const SLOT_A_ADDRESS = 0x08004000;
export const SLOT_A_SIZE = 0x3c000; // sectors 1 to 5, up to slot B at 0x08040000
const FLASH_KB_NEEDED = 512; // slot B ends at the end of the STM32F411CE's 512 KB
const SRAM_FIRST = 0x20000000;
const SRAM_LIMIT = 0x20020000; // 128 KB

// The bootloader's info words at its end, and slot A's header (fork/stm32/lib/boot/src/gm_slots_logic.h, the one source;
// fork/scripts/build/gm_slot_header.py copies it).
const BL_INFO_OFFSET = 0x3ff0;
const BL_INFO_MAGIC = 0x4c424d47; // "GMBL"
const SLOT_MAGIC = 0x31534d47; // "GMS1"
const SLOT_HEADER_BYTES = 512;
const SLOT_WORD_SIZE = 3;
const SLOT_WORD_SLOT = 9;

// Cortex-M4 debug registers (ARMv7-M architecture manual, C1.6).
const DHCSR = 0xe000edf0;
const DEMCR = 0xe000edfc;
const AIRCR = 0xe000ed0c;
const DHCSR_KEY = 0xa05f0000;
const DHCSR_C_DEBUGEN = 1 << 0;
const DHCSR_C_HALT = 1 << 1;
const DHCSR_S_HALT = 1 << 17;
const DEMCR_VC_CORERESET = 1 << 0;
const AIRCR_SYSRESETREQ = 0x05fa0004;

// STM32F411 (RM0383 chapters 3 and 23).
const DBGMCU_IDCODE = 0xe0042000;
const DBGMCU_APB1_FZ = 0xe0042008;
const DBG_WWDG_STOP = 1 << 11;
const DBG_IWDG_STOP = 1 << 12;
const FLASH_SIZE_WORD = 0x1fff7a20; // the flash size in KB is the upper half-word (0x1FFF7A22)
const DEV_ID_F411 = 0x431;
const DEV_ID_F401 = [0x423, 0x433];

const FLASH_KEYR = 0x40023c04;
const FLASH_SR = 0x40023c0c;
const FLASH_CR = 0x40023c10;
const FLASH_OPTCR = 0x40023c14;
const FLASH_KEY1 = 0x45670123;
const FLASH_KEY2 = 0xcdef89ab;
const CR_PG = 1 << 0;
const CR_MER = 1 << 2;
const CR_PSIZE_X32 = 2 << 8; // 32-bit parallelism, allowed from 2.7 V
const CR_STRT = 1 << 16;
const CR_LOCK = 1 << 31;
const SR_BSY = 1 << 16;
const SR_ERRORS = 0x1f2; // RDERR, PGSERR, PGPERR, PGAERR, WRPERR, OPERR
const SR_CLEAR = SR_ERRORS | 1; // and EOP; all are cleared by writing 1
const OPTCR_RDP_SHIFT = 8;
const OPTCR_NWRP_SHIFT = 16;
const OPTCR_SPRMOD = 1 << 31;
const RDP_LEVEL_0 = 0xaa;

// ST-Link commands beyond webstlink's (the same numbers as OpenOCD's stlink_usb.c).
const STLINK_DEBUG_COMMAND = 0xf2;
const STLINK_DEBUG_EXIT = 0x21;
const STLINK_DEBUG_APIV2_WRITEDEBUGREG = 0x35;
const STLINK_DEBUG_APIV2_READDEBUGREG = 0x36;
const STLINK_DEBUG_APIV2_GETLASTRWSTATUS = 0x3b;
const STLINK_DEBUG_ERR_OK = 0x80;

const MIN_VOLTAGE = 2.7; // below it, 32-bit programming is not allowed (RM0383 table 7)
const SWD_FREQUENCY = 950000; // slower than OpenOCD's 2 MHz, for jumper wires
const MASS_ERASE_TIMEOUT_MS = 40000; // datasheet maximum 16 s at x32
const BLOCK_TIMEOUT_MS = 1000;
const BLOCK = 1024; // the ST-Link V2's largest memory transfer

// The writer routine pystlink runs in SRAM for 32-bit programming: copies R2 bytes from R0 to R1 one word at a time,
// waits for BSY to clear after each, and stops at a breakpoint when it is done or FLASH_SR shows anything but zero.
// R4 = FLASH_SR, R5 = BSY.
const WRITER_CODE = new Uint8Array([
  0x03, 0x68, // ldr  r3, [r0]
  0x0b, 0x60, // str  r3, [r1]
  0x23, 0x68, // ldr  r3, [r4]      test_busy:
  0x2b, 0x42, // tst  r3, r5
  0xfc, 0xd1, // bne  test_busy
  0x00, 0x2b, // cmp  r3, #0
  0x04, 0xd1, // bne  exit
  0x04, 0x30, // adds r0, #4
  0x04, 0x31, // adds r1, #4
  0x04, 0x3a, // subs r2, #4
  0x00, 0x2a, // cmp  r2, #0
  0xf3, 0xd1, // bne  write
  0x00, 0xbe, // bkpt 0              exit:
  0x00, 0xbf, // nop, so the routine is whole words for the ST-Link's 32-bit write
]);
const WRITER_ADDRESS = SRAM_FIRST;
const WRITER_DATA = SRAM_FIRST + 256;
const REG = { R0: 0, R1: 1, R2: 2, R4: 4, R5: 5, PC: 15, XPSR: 16 };
const XPSR_THUMB = 1 << 24;

export class FlashError extends Error {}

const hex = (v, digits = 8) => '0x' + (v >>> 0).toString(16).toUpperCase().padStart(digits, '0');
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const word = (bytes, offset) =>
  (bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) | (bytes[offset + 3] << 24)) >>> 0;

function checkVectors(bytes, offset, codeFirst, codeLimit, what) {
  const sp = word(bytes, offset);
  const reset = word(bytes, offset + 4);
  if (sp < SRAM_FIRST || sp > SRAM_LIMIT || sp % 4) {
    throw new FlashError(`${what}: its initial stack pointer ${hex(sp)} is not in the STM32F411's RAM`);
  }
  if (!(reset & 1) || reset < codeFirst || reset >= codeLimit) {
    throw new FlashError(`${what}: its reset vector ${hex(reset)} is not in its own flash area`);
  }
}

// Checks that the two files are the fork's bootloader and a slot A build, so a swapped, truncated or wrong file is
// refused before the chip is erased.
export function checkImages({ bootloader, slotA }) {
  if (!(bootloader instanceof Uint8Array) || !(slotA instanceof Uint8Array)) {
    throw new FlashError('Both files are needed: the bootloader and slot A');
  }
  if (bootloader.length !== BOOTLOADER_SIZE) {
    throw new FlashError(
      `The bootloader file has ${bootloader.length} bytes, not ${BOOTLOADER_SIZE}: ` +
        'is it controller-stm32-blackpill-bootloader.bin?',
    );
  }
  if (word(bootloader, BL_INFO_OFFSET) !== BL_INFO_MAGIC) {
    throw new FlashError('The bootloader file does not end with the fork bootloader\'s "GMBL" info words');
  }
  checkVectors(bootloader, 0, BOOTLOADER_ADDRESS, BOOTLOADER_ADDRESS + BL_INFO_OFFSET, 'The bootloader file');

  if (slotA.length <= SLOT_HEADER_BYTES || slotA.length > SLOT_A_SIZE) {
    throw new FlashError(
      `The slot A file has ${slotA.length} bytes; it must be more than ${SLOT_HEADER_BYTES} and at most ${SLOT_A_SIZE}`,
    );
  }
  if (word(slotA, 0) !== SLOT_MAGIC) {
    throw new FlashError('The slot A file does not start with a slot header ("GMS1"): is it controller-stm32-blackpill-slot-a.bin?');
  }
  if (word(slotA, SLOT_WORD_SLOT * 4) !== 0) {
    throw new FlashError('The slot file is linked for slot B; the ST-Link install needs the slot A file');
  }
  if (word(slotA, SLOT_WORD_SIZE * 4) !== slotA.length - SLOT_HEADER_BYTES) {
    throw new FlashError('The slot A file is not as long as its header says: the download may be incomplete');
  }
  checkVectors(slotA, SLOT_HEADER_BYTES, SLOT_A_ADDRESS + SLOT_HEADER_BYTES, SLOT_A_ADDRESS + SLOT_A_SIZE, 'The slot A file');
}

function padToWord(bytes) {
  if (bytes.length % 4 === 0) return bytes;
  const padded = new Uint8Array(bytes.length + 4 - (bytes.length % 4)).fill(0xff);
  padded.set(bytes);
  return padded;
}

// The chip, through an ST-Link whose USB device is open. Register access checks the ST-Link's status on every command,
// and memory access asks for the status of the last transfer, so a failed SWD transfer is an error and never a value.
class Target {
  constructor(stlink) {
    this.stlink = stlink;
    this.connector = stlink._connector;
  }

  static checkStatus(status, what) {
    if (status !== STLINK_DEBUG_ERR_OK) {
      throw new FlashError(`The ST-Link reported error ${hex(status, 2)} on ${what}: check the four SWD wires`);
    }
  }

  async read32(address) {
    const cmd = new DataView(new ArrayBuffer(6));
    cmd.setUint8(0, STLINK_DEBUG_COMMAND);
    cmd.setUint8(1, STLINK_DEBUG_APIV2_READDEBUGREG);
    cmd.setUint32(2, address, true);
    const rx = await this.connector.xfer(cmd, { rx_len: 8 });
    Target.checkStatus(rx.getUint8(0), `reading ${hex(address)}`);
    return rx.getUint32(4, true);
  }

  async write32(address, value) {
    const cmd = new DataView(new ArrayBuffer(10));
    cmd.setUint8(0, STLINK_DEBUG_COMMAND);
    cmd.setUint8(1, STLINK_DEBUG_APIV2_WRITEDEBUGREG);
    cmd.setUint32(2, address, true);
    cmd.setUint32(6, value >>> 0, true);
    const rx = await this.connector.xfer(cmd, { rx_len: 2 });
    Target.checkStatus(rx.getUint8(0), `writing ${hex(address)}`);
  }

  // The reset starts while the debug port is still finishing this write, so the ST-Link may report a fault or wait
  // for it; OpenOCD and pystlink ignore that status too. What follows the reset checks that it happened.
  async requestReset() {
    const cmd = new DataView(new ArrayBuffer(10));
    cmd.setUint8(0, STLINK_DEBUG_COMMAND);
    cmd.setUint8(1, STLINK_DEBUG_APIV2_WRITEDEBUGREG);
    cmd.setUint32(2, AIRCR, true);
    cmd.setUint32(6, AIRCR_SYSRESETREQ, true);
    await this.connector.xfer(cmd, { rx_len: 2 });
  }

  async lastTransferOk(what) {
    const rx = await this.connector.xfer([STLINK_DEBUG_COMMAND, STLINK_DEBUG_APIV2_GETLASTRWSTATUS], { rx_len: 2 });
    Target.checkStatus(rx.getUint8(0), what);
  }

  async readMemory(address, length) {
    const out = new Uint8Array(length);
    for (let done = 0; done < length; done += BLOCK) {
      const size = Math.min(BLOCK, length - done);
      const rx = await this.stlink.get_mem32(address + done, size);
      await this.lastTransferOk(`reading memory at ${hex(address + done)}`);
      const chunk = new Uint8Array(rx.buffer, rx.byteOffset, rx.byteLength);
      if (chunk.length !== size) {
        throw new FlashError(`The ST-Link returned ${chunk.length} bytes instead of ${size} at ${hex(address + done)}`);
      }
      out.set(chunk, done);
    }
    return out;
  }

  async writeMemory(address, bytes) {
    await this.stlink.set_mem32(address, bytes);
    await this.lastTransferOk(`writing memory at ${hex(address)}`);
  }

  async setRegister(index, value) {
    const rx = await this.stlink.set_reg(index, value >>> 0);
    Target.checkStatus(rx.getUint8(0), `setting core register ${index}`);
  }

  async getRegister(index) {
    return (await this.stlink.get_reg(index)) >>> 0;
  }

  async waitHalted(timeoutMs, what) {
    const end = Date.now() + timeoutMs;
    for (;;) {
      if ((await this.read32(DHCSR)) & DHCSR_S_HALT) return;
      if (Date.now() > end) throw new FlashError(`The core did not halt ${what}`);
      await sleep(5);
    }
  }

  // Resets the chip and stops it before its first instruction, so the old firmware never runs during the flash.
  async resetHalt() {
    await this.write32(DHCSR, DHCSR_KEY | DHCSR_C_DEBUGEN | DHCSR_C_HALT);
    await this.write32(DEMCR, DEMCR_VC_CORERESET);
    await this.requestReset();
    await sleep(20);
    await this.waitHalted(1000, 'after the reset');
  }

  // Starts the new firmware: run, a reset without the halt, and the debug logic switched off.
  async resetRun() {
    await this.write32(DEMCR, 0);
    await this.write32(DHCSR, DHCSR_KEY | DHCSR_C_DEBUGEN);
    await this.requestReset();
    await sleep(20);
    await this.write32(DHCSR, DHCSR_KEY);
    await this.connector.xfer([STLINK_DEBUG_COMMAND, STLINK_DEBUG_EXIT]);
  }
}

class Flash {
  constructor(target) {
    this.t = target;
  }

  async checkErrors(what) {
    const sr = await this.t.read32(FLASH_SR);
    if (sr & SR_ERRORS) {
      throw new FlashError(`The flash reported an error after ${what} (FLASH_SR ${hex(sr)})`);
    }
    return sr;
  }

  async unlock() {
    if ((await this.t.read32(FLASH_CR)) & CR_LOCK) {
      await this.t.write32(FLASH_KEYR, FLASH_KEY1);
      await this.t.write32(FLASH_KEYR, FLASH_KEY2);
    }
    if ((await this.t.read32(FLASH_CR)) & CR_LOCK) {
      throw new FlashError('The flash did not unlock');
    }
    // Error bits left by anything earlier would stop the erase or be taken for this run's errors.
    await this.t.write32(FLASH_SR, SR_CLEAR);
    await this.checkErrors('clearing its status');
  }

  async lock() {
    await this.t.write32(FLASH_CR, CR_LOCK);
  }

  async massErase(onProgress, onStart) {
    await this.t.write32(FLASH_CR, CR_MER | CR_PSIZE_X32);
    // Before the write that starts it: if that write's answer is lost, the chip may be erasing all the same.
    onStart?.();
    await this.t.write32(FLASH_CR, CR_MER | CR_PSIZE_X32 | CR_STRT);
    const start = Date.now();
    for (;;) {
      const sr = await this.t.read32(FLASH_SR);
      if (!(sr & SR_BSY)) break;
      const elapsed = Date.now() - start;
      if (elapsed > MASS_ERASE_TIMEOUT_MS) {
        throw new FlashError(`The erase did not finish in ${MASS_ERASE_TIMEOUT_MS / 1000} s`);
      }
      onProgress?.(Math.min(0.95, elapsed / 16000));
      await sleep(100);
    }
    await this.checkErrors('the erase');
    await this.t.write32(FLASH_CR, 0);
  }

  async prepareWriter() {
    await this.t.writeMemory(WRITER_ADDRESS, WRITER_CODE);
    await this.t.setRegister(REG.R4, FLASH_SR);
    await this.t.setRegister(REG.R5, SR_BSY);
    await this.t.write32(FLASH_CR, CR_PG | CR_PSIZE_X32);
  }

  async writeBlock(address, block) {
    await this.t.writeMemory(WRITER_DATA, block);
    await this.t.setRegister(REG.R0, WRITER_DATA);
    await this.t.setRegister(REG.R1, address);
    await this.t.setRegister(REG.R2, block.length);
    await this.t.setRegister(REG.XPSR, XPSR_THUMB);
    await this.t.setRegister(REG.PC, WRITER_ADDRESS);
    await this.t.write32(DHCSR, DHCSR_KEY | DHCSR_C_DEBUGEN); // run
    await this.t.waitHalted(BLOCK_TIMEOUT_MS, `after writing the block at ${hex(address)}`);
    await this.checkErrors(`writing the block at ${hex(address)}`);
    const left = await this.t.getRegister(REG.R2);
    if (left !== 0) {
      throw new FlashError(`The writer stopped with ${left} bytes left in the block at ${hex(address)}`);
    }
  }

  async write(address, bytes, onProgress) {
    const data = padToWord(bytes);
    for (let done = 0; done < data.length; done += BLOCK) {
      const block = data.subarray(done, Math.min(done + BLOCK, data.length));
      // After the mass erase, a block of 0xFF is already in flash; the read-back checks it all the same.
      if (!block.every(b => b === 0xff)) {
        await this.writeBlock(address + done, block);
      }
      onProgress?.((done + block.length) / data.length);
    }
  }
}

async function verify(target, address, image, onProgress) {
  // The flash holds the image padded with erased bytes to whole words, and every one of them is checked.
  const expected = padToWord(image);
  let firstBad = -1;
  let bad = 0;
  for (let done = 0; done < expected.length; done += BLOCK * 8) {
    const size = Math.min(BLOCK * 8, expected.length - done);
    const got = await target.readMemory(address + done, size);
    for (let i = 0; i < size; i++) {
      if (got[i] !== expected[done + i]) {
        if (firstBad < 0) firstBad = done + i;
        bad++;
      }
    }
    onProgress?.((done + size) / expected.length);
  }
  if (bad) {
    throw new FlashError(
      `Read-back FAILED: ${bad} bytes differ, the first at ${hex(address + firstBad)}`,
    );
  }
}

// Opens the ST-Link's USB device and puts it into SWD mode. Returns the webstlink object.
export async function openStlink(device, log) {
  const connector = new Connector(device);
  await connector.connect();
  const stlink = new Stlink(connector, null);
  try {
    try {
      await stlink.read_version();
    } catch (e) {
      if (!(e instanceof Warning) || stlink.ver_api === 1) throw e;
      log?.(`Warning: ${e.message}`);
    }
    await stlink.leave_state();
    await stlink.read_target_voltage();
    await stlink.set_swd_freq(SWD_FREQUENCY);
    await stlink.enter_debug_swd();
    await stlink.read_coreid();
  } catch (e) {
    await connector.disconnect();
    throw e;
  }
  log?.(`ST-Link/${stlink.ver_str}, target voltage ${stlink.target_voltage?.toFixed(2) ?? 'unknown'} V`);
  return stlink;
}

export async function closeStlink(stlink) {
  try {
    await stlink.clean_exit();
  } finally {
    await stlink._connector.disconnect();
  }
}

// The whole install. `step(name)` names each stage, `progress(fraction)` reports within it, `log(text)` adds a line, and
// `erasing()` says that the chip's old contents may be gone from here on. Throws FlashError (or a USB error)
// and stops at the first problem.
export async function flashBlackPill(
  stlink,
  images,
  { log = () => {}, step = () => {}, progress = () => {}, erasing = () => {} } = {},
) {
  checkImages(images);
  const target = new Target(stlink);
  const flash = new Flash(target);

  step('Checking the chip');
  const voltage = stlink.target_voltage;
  if (voltage == null || voltage < MIN_VOLTAGE) {
    throw new FlashError(
      `The ST-Link measures ${voltage == null ? 'no' : voltage.toFixed(2) + ' V'} on its 3.3 V pin (at least ` +
        `${MIN_VOLTAGE} V is needed): check the 3V3 and GND wires`,
    );
  }
  await target.resetHalt();
  const idcode = await target.read32(DBGMCU_IDCODE);
  const devId = idcode & 0xfff;
  if (DEV_ID_F401.includes(devId)) {
    throw new FlashError('This BlackPill has an STM32F401, which the fork does not support; it needs an STM32F411');
  }
  if (devId !== DEV_ID_F411) {
    throw new FlashError(`The chip is not an STM32F411 (device ID ${hex(devId, 3)}): nothing was changed`);
  }
  const flashKb = (await target.read32(FLASH_SIZE_WORD)) >>> 16;
  log(`STM32F411, revision ${hex(idcode >>> 16, 4)}, ${flashKb} KB flash`);
  if (flashKb < FLASH_KB_NEEDED) {
    throw new FlashError(`This STM32F411 has ${flashKb} KB of flash; the fork needs the 512 KB STM32F411CE`);
  }
  const optcr = await target.read32(FLASH_OPTCR);
  const rdp = (optcr >>> OPTCR_RDP_SHIFT) & 0xff;
  if (rdp !== RDP_LEVEL_0) {
    throw new FlashError(
      `The chip is read-protected (RDP ${hex(rdp, 2)}). Removing that needs STM32CubeProgrammer; nothing was changed`,
    );
  }
  const nwrp = (optcr >>> OPTCR_NWRP_SHIFT) & 0xff;
  if (optcr & OPTCR_SPRMOD || nwrp !== 0xff) {
    throw new FlashError(
      `Some flash sectors are write-protected (FLASH_OPTCR ${hex(optcr)}). Removing that needs ` +
        'STM32CubeProgrammer; nothing was changed',
    );
  }
  // Stop the watchdogs while the core is halted, in case the option bytes start the independent one at reset.
  await target.write32(DBGMCU_APB1_FZ, (await target.read32(DBGMCU_APB1_FZ)) | DBG_IWDG_STOP | DBG_WWDG_STOP);

  step('Erasing the whole chip');
  await flash.unlock();
  log('Erasing: this removes Gaggiuino, or whatever the BlackPill held');
  await flash.massErase(progress, erasing);
  progress(1);
  log('Erased');

  step('Writing the bootloader');
  await flash.prepareWriter();
  await flash.write(BOOTLOADER_ADDRESS, images.bootloader, progress);
  log(`Bootloader written at ${hex(BOOTLOADER_ADDRESS)}`);

  step('Writing the controller (slot A)');
  await flash.write(SLOT_A_ADDRESS, images.slotA, progress);
  log(`Slot A written at ${hex(SLOT_A_ADDRESS)}`);
  await target.write32(FLASH_CR, 0);
  await flash.lock();

  step('Reading back the bootloader');
  await verify(target, BOOTLOADER_ADDRESS, images.bootloader, progress);
  log(`Bootloader verified: all ${images.bootloader.length} bytes match`);
  step('Reading back the controller');
  await verify(target, SLOT_A_ADDRESS, images.slotA, progress);
  log(`Slot A verified: all ${images.slotA.length} bytes match`);

  step('Starting the new firmware');
  await target.resetRun();
  log('Reset: the BlackPill now runs the fork');
}
