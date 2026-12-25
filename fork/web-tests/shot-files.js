// The two binary files the shot history is made of, as the module writes them (shot_log_format.h), cut to what the pages
// under test read.

const INDEX_HEADER_SIZE = 32;
const INDEX_ENTRY_SIZE = 128;
const SHOT_HEADER_SIZE = 512;
const TRANSITIONS_AT = 110;
const TRANSITION_SIZE = 29;
const MAX_TRANSITIONS = 12;
const SAMPLE_MS = 250;
// The time takes 4 bytes, each of the other 13 fields 2.
const ALL_FIELDS = 0x3fff;
const SAMPLE_SIZE = 30;

// index.bin with one completed shot per { id, profile, seconds, weight (g), rating }, the newest last.
export function shotIndex(shots) {
  const file = Buffer.alloc(INDEX_HEADER_SIZE + shots.length * INDEX_ENTRY_SIZE);
  file.write('SIDX', 0, 'latin1');
  file.writeUInt16LE(1, 4);
  file.writeUInt16LE(INDEX_ENTRY_SIZE, 6);
  file.writeUInt32LE(shots.length, 8);
  shots.forEach(({ id, profile = '', seconds = 0, weight = 0, rating = 0 }, i) => {
    const entry = INDEX_HEADER_SIZE + i * INDEX_ENTRY_SIZE;
    file.writeUInt32LE(id, entry);
    file.writeUInt32LE(1_780_000_000 + id, entry + 4);
    file.writeUInt32LE(seconds * 1000, entry + 8);
    file.writeUInt16LE(Math.round(weight * 10), entry + 12);
    file.writeUInt8(rating, entry + 14);
    file.writeUInt8(1, entry + 15);
    file.write(profile, entry + 48, 47, 'utf8');
  });
  return file;
}

// A .slog of phases that each hold { name, seconds, pressure (bar), flow (the machine's estimate, ml/s), weightFlow (what
// the scale sees, g/s), temperature (the phase's target, °C) }.
export function shotFile(phases, profile = '') {
  const samples = [];
  let weight = 0;
  phases.forEach((phase, number) => {
    for (let i = 0; i < (phase.seconds * 1000) / SAMPLE_MS; i++) {
      weight += ((phase.weightFlow ?? 0) * SAMPLE_MS) / 1000;
      samples.push({ ...phase, number, weight, first: i === 0 });
    }
  });
  const file = Buffer.alloc(SHOT_HEADER_SIZE + samples.length * SAMPLE_SIZE);
  file.write('SHOT', 0, 'latin1');
  file.writeUInt8(8, 4);
  file.writeUInt8(SAMPLE_SIZE, 5);
  file.writeUInt16LE(SHOT_HEADER_SIZE, 6);
  file.writeUInt16LE(SAMPLE_MS, 8);
  file.writeUInt32LE(ALL_FIELDS, 12);
  file.writeUInt32LE(samples.length, 16);
  file.writeUInt32LE(samples.length * SAMPLE_MS, 20);
  file.write(profile, 60, 47, 'utf8');
  file.writeUInt8(phases.length, TRANSITIONS_AT + MAX_TRANSITIONS * TRANSITION_SIZE);
  samples.forEach((s, i) => {
    if (s.first) {
      const transition = TRANSITIONS_AT + s.number * TRANSITION_SIZE;
      file.writeUInt16LE(i, transition);
      file.writeUInt8(s.number, transition + 2);
      file.write(s.name, transition + 4, TRANSITION_SIZE - 5, 'utf8');
    }
    const time = SHOT_HEADER_SIZE + i * SAMPLE_SIZE;
    const field = number => time + 2 + number * 2;
    file.writeUInt32LE((i + 1) * SAMPLE_MS, time);
    file.writeUInt16LE(Math.round((s.temperature ?? 0) * 10), field(1));
    file.writeUInt16LE(Math.round(s.pressure * 10), field(3));
    file.writeUInt16LE(Math.round(s.pressure * 10), field(4));
    file.writeInt16LE(Math.round(s.flow * 100), field(5));
    file.writeUInt16LE(Math.round(s.weight * 10), field(9));
  });
  return file;
}
