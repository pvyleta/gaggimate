// A simulated ST-Link V2 with an STM32F411 behind it, at the level of WebUSB transfers, so the tests run the vendored
// webstlink transport and blackpill-flash.js unchanged. The chip model covers what the flasher uses: the debug
// registers, a reset, the flash controller (keys, mass erase, 32-bit programming, error bits, option bytes) and the
// writer routine in SRAM, run as what it does rather than instruction by instruction.

const FLASH_BASE = 0x08000000;
const SRAM_BASE = 0x20000000;

const DHCSR = 0xe000edf0;
const DEMCR = 0xe000edfc;
const AIRCR = 0xe000ed0c;
const DBGMCU_IDCODE = 0xe0042000;
const DBGMCU_APB1_FZ = 0xe0042008;
const FLASH_SIZE_WORD = 0x1fff7a20;
const FLASH_KEYR = 0x40023c04;
const FLASH_SR = 0x40023c0c;
const FLASH_CR = 0x40023c10;
const FLASH_OPTCR = 0x40023c14;

const SR_BSY = 1 << 16;
const SR_WRPERR = 1 << 4;
const SR_PGSERR = 1 << 7;

// The routine blackpill-flash.js loads; the model runs it only when SRAM holds exactly these bytes.
export const WRITER_CODE = [
  0x03, 0x68, 0x0b, 0x60, 0x23, 0x68, 0x2b, 0x42, 0xfc, 0xd1, 0x00, 0x2b, 0x04, 0xd1, 0x04, 0x30, 0x04, 0x31, 0x04,
  0x3a, 0x00, 0x2a, 0xf3, 0xd1, 0x00, 0xbe,
];

export class SimulatedF411 {
  constructor({
    devId = 0x431,
    flashKb = 512,
    optcr = 0x0fffaaed,
    voltage = 3.3,
    corruptAt = null, // a flash address whose programmed byte comes out wrong
    eraseBusyReads = 3,
    resetWriteStatus = 0x80, // what the ST-Link answers to the write that resets the chip
  } = {}) {
    this.resetWriteStatus = resetWriteStatus;
    this.devId = devId;
    this.flashKb = flashKb;
    this.optcr = optcr >>> 0;
    this.voltage = voltage;
    this.corruptAt = corruptAt;
    this.eraseBusyReads = eraseBusyReads;
    this.flash = new Uint8Array(flashKb * 1024);
    // The old firmware: anything but erased.
    for (let i = 0; i < this.flash.length; i++) this.flash[i] = (i * 31 + 7) & 0xff;
    this.sram = new Uint8Array(128 * 1024);
    this.regs = new Uint32Array(21);
    this.halted = false;
    this.debugen = false;
    this.demcr = 0;
    this.apb1fz = 0;
    this.locked = true;
    this.keyStep = 0;
    this.cr = 0;
    this.sr = 0;
    this.busyReads = 0;
    this.massErases = 0;
    this.resets = 0;
    this.runningFirmware = true;
  }

  flashIndex(address, length = 1) {
    const i = address - FLASH_BASE;
    return i >= 0 && i + length <= this.flash.length ? i : -1;
  }

  sramIndex(address, length = 1) {
    const i = address - SRAM_BASE;
    return i >= 0 && i + length <= this.sram.length ? i : -1;
  }

  readMemory(address, length) {
    let i = this.flashIndex(address, length);
    if (i >= 0) return this.flash.slice(i, i + length);
    i = this.sramIndex(address, length);
    if (i >= 0) return this.sram.slice(i, i + length);
    if (length === 4) {
      const v = this.read32(address);
      return new Uint8Array(new Uint32Array([v]).buffer);
    }
    throw new Error(`mock: read of ${length} bytes at ${address.toString(16)}`);
  }

  writeMemory(address, bytes) {
    const i = this.sramIndex(address, bytes.length);
    if (i < 0) throw new Error(`mock: write of ${bytes.length} bytes at ${address.toString(16)} outside SRAM`);
    this.sram.set(bytes, i);
  }

  read32(address) {
    switch (address) {
      case DHCSR:
        return ((this.halted ? 1 << 17 : 0) | (this.debugen ? 1 : 0) | (this.halted ? 2 : 0)) >>> 0;
      case DEMCR:
        return this.demcr;
      case DBGMCU_IDCODE:
        return (0x1000 << 16) | this.devId;
      case DBGMCU_APB1_FZ:
        return this.apb1fz;
      case FLASH_SIZE_WORD:
        return (this.flashKb << 16) >>> 0;
      case FLASH_SR:
        if (this.busyReads > 0) {
          this.busyReads--;
          return (this.sr | SR_BSY) >>> 0;
        }
        return this.sr;
      case FLASH_CR:
        return ((this.locked ? 1 << 31 : 0) | this.cr) >>> 0;
      case FLASH_OPTCR:
        return this.optcr;
    }
    const i = this.flashIndex(address, 4) >= 0 ? this.flashIndex(address, 4) : -1;
    if (i >= 0) return new DataView(this.flash.buffer).getUint32(i, true);
    const s = this.sramIndex(address, 4);
    if (s >= 0) return new DataView(this.sram.buffer).getUint32(s, true);
    throw new Error(`mock: read32 at ${address.toString(16)}`);
  }

  write32(address, value) {
    value >>>= 0;
    switch (address) {
      case DHCSR:
        if ((value & 0xffff0000) >>> 0 !== 0xa05f0000) return;
        this.debugen = !!(value & 1);
        if (value & 2) {
          this.halted = true;
        } else if (this.debugen && this.halted) {
          this.run();
        }
        return;
      case DEMCR:
        this.demcr = value;
        return;
      case AIRCR:
        if (value === 0x05fa0004) this.reset();
        return;
      case DBGMCU_APB1_FZ:
        this.apb1fz = value;
        return;
      case FLASH_KEYR:
        if (this.keyStep === 0 && value === 0x45670123) this.keyStep = 1;
        else if (this.keyStep === 1 && value === 0xcdef89ab) this.locked = false;
        else this.keyStep = 2; // a wrong key locks the flash until the next reset
        return;
      case FLASH_SR:
        this.sr &= ~value;
        return;
      case FLASH_CR:
        this.writeCr(value);
        return;
    }
    const s = this.sramIndex(address, 4);
    if (s >= 0) {
      new DataView(this.sram.buffer).setUint32(s, value, true);
      return;
    }
    throw new Error(`mock: write32 at ${address.toString(16)}`);
  }

  writeCr(value) {
    if (this.locked) return;
    if (value & (1 << 31)) {
      this.locked = true;
      this.keyStep = 0;
      this.cr = 0;
      return;
    }
    this.cr = value & 0x7fffffff;
    if (value & (1 << 16) && value & (1 << 2)) {
      if (((this.optcr >>> 16) & 0xff) !== 0xff || this.optcr & (1 << 31)) {
        this.sr |= SR_WRPERR;
        return;
      }
      if (((value >>> 8) & 3) !== 2) throw new Error('mock: the erase must use x32 parallelism');
      this.flash.fill(0xff);
      this.massErases++;
      this.busyReads = this.eraseBusyReads;
      this.cr &= ~(1 << 16);
    }
  }

  programWord(address, value) {
    const i = this.flashIndex(address, 4);
    if (this.locked || !(this.cr & 1) || ((this.cr >>> 8) & 3) !== 2 || i < 0 || address % 4) {
      this.sr |= SR_PGSERR;
      return;
    }
    for (let b = 0; b < 4; b++) {
      let byte = (value >>> (8 * b)) & 0xff;
      if (this.corruptAt === address + b) byte ^= 0x01;
      this.flash[i + b] &= byte; // flash only clears bits
    }
  }

  run() {
    const pc = this.regs[15];
    const s = this.sramIndex(pc, WRITER_CODE.length);
    if (s >= 0 && WRITER_CODE.every((b, k) => this.sram[s + k] === b)) {
      if (this.regs[4] !== FLASH_SR || this.regs[5] !== SR_BSY) throw new Error('mock: the writer needs R4 and R5 set');
      if (!(this.regs[16] & (1 << 24))) throw new Error('mock: the core runs Thumb code only');
      while (this.regs[2] !== 0) {
        this.programWord(this.regs[1], this.read32(this.regs[0]));
        if (this.sr !== 0) break;
        this.regs[0] += 4;
        this.regs[1] += 4;
        this.regs[2] -= 4;
      }
      this.halted = true; // bkpt
      return;
    }
    this.halted = false;
    this.runningFirmware = true;
  }

  reset() {
    this.resets++;
    this.locked = true;
    this.keyStep = 0;
    this.cr = 0;
    this.sr = 0;
    this.regs.fill(0);
    this.regs[16] = 1 << 24;
    if (this.demcr & 1) {
      this.halted = true;
      this.runningFirmware = false;
    } else {
      this.halted = false;
      this.runningFirmware = true;
    }
  }
}

// The USB side: a WebUSB-shaped device that speaks the ST-Link V2 protocol (the commands webstlink and
// blackpill-flash.js send).
export class MockStlinkDevice {
  constructor(chip) {
    this.chip = chip;
    this.vendorId = 0x0483;
    this.productId = 0x3748;
    this.configuration = null;
    this.opened = false;
    this.pendingIn = null;
    this.pendingWrite = null;
    this.mode = 1; // mass storage, as an ST-Link starts
    this.lastRwStatus = 0x80;
    this.log = [];
  }

  async open() {
    this.opened = true;
    this.configuration = { configurationValue: 1, interfaces: [{ claimed: false, alternate: { alternateSetting: 0 } }] };
  }
  async selectConfiguration() {}
  async claimInterface() {
    this.configuration.interfaces[0].claimed = true;
  }
  async selectAlternateInterface() {}
  async close() {
    this.opened = false;
  }

  respond(bytes) {
    this.pendingIn = Uint8Array.from(bytes);
  }

  async transferOut(endpoint, data) {
    const bytes = new Uint8Array(data.buffer ? data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength) : data);
    if (this.pendingWrite) {
      const { address } = this.pendingWrite;
      this.pendingWrite = null;
      this.chip.writeMemory(address, bytes);
      return { status: 'ok', bytesWritten: bytes.length };
    }
    this.command(new DataView(bytes.buffer));
    return { status: 'ok', bytesWritten: bytes.length };
  }

  async transferIn(endpoint, length) {
    const out = this.pendingIn ?? new Uint8Array(0);
    this.pendingIn = null;
    const copy = out.slice(0, length);
    return { status: 'ok', data: new DataView(copy.buffer) };
  }

  command(cmd) {
    const c = this.chip;
    const op = cmd.getUint8(0);
    const le32 = o => cmd.getUint32(o, true);
    const word = v => [v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff];
    switch (op) {
      case 0xf1: // GET_VERSION: V2, JTAG 37, SWIM 7
        this.respond([(2 << 4) | (37 >> 2), ((37 & 3) << 6) | 7, 0x83, 0x04, 0x48, 0x37]);
        return;
      case 0xf5:
        this.respond([this.mode, 0]);
        return;
      case 0xf3:
        this.mode = 1;
        return;
      case 0xf7: {
        const a0 = 1000;
        const a1 = Math.round((c.voltage * a0) / 2.4);
        this.respond([...word(a0), ...word(a1)]);
        return;
      }
      case 0xf2:
        break;
      default:
        throw new Error(`mock: command ${op.toString(16)}`);
    }
    const sub = cmd.getUint8(1);
    this.log.push(sub);
    switch (sub) {
      case 0x43: // SWD frequency
      case 0x30: // enter SWD
        this.mode = 2;
        this.respond([0x80, 0]);
        return;
      case 0x21: // exit debug
        this.mode = 1;
        c.debugen = false;
        return;
      case 0x22:
        this.respond(word(0x2ba01477));
        return;
      case 0x35:
        c.write32(le32(2), le32(6));
        this.respond([le32(2) === AIRCR ? c.resetWriteStatus : 0x80, 0]);
        return;
      case 0x36:
        this.respond([0x80, 0, 0, 0, ...word(c.read32(le32(2)))]);
        return;
      case 0x33:
        this.respond([0x80, 0, 0, 0, ...word(c.regs[cmd.getUint8(2)])]);
        return;
      case 0x34:
        c.regs[cmd.getUint8(2)] = le32(3);
        this.respond([0x80, 0]);
        return;
      case 0x07: // read memory, 32-bit
      case 0x0c:
        this.respond(c.readMemory(le32(2), le32(6)));
        return;
      case 0x08: // write memory: the data follows in the next transfer
      case 0x0d:
        this.pendingWrite = { address: le32(2) };
        return;
      case 0x3b:
        this.respond([this.lastRwStatus, 0]);
        return;
      default:
        throw new Error(`mock: debug command ${sub.toString(16)}`);
    }
  }
}
