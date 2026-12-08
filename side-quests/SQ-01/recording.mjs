// Reading a recording made by record_status.mjs, shared by check_recording.mjs and
// fit_budget.mjs.

import { existsSync, readFileSync } from 'node:fs';

export const MODES = ['standby', 'brew', 'steam', 'water', 'grind'];
export const MODE_STEAM = 2;
export const DEFAULT_OFFSET = 8;

export function parseCsv(text) {
    const lines = text.split(/\r?\n/).filter(l => l.length);
    const header = splitLine(lines[0]);
    return lines.slice(1).map(l => {
        const cells = splitLine(l);
        const row = {};
        header.forEach((h, i) => (row[h] = cells[i] ?? ''));
        return row;
    });
}

function splitLine(line) {
    const out = [];
    let cur = '';
    let quoted = false;
    for (let i = 0; i < line.length; i++) {
        const ch = line[i];
        if (quoted) {
            if (ch === '"' && line[i + 1] === '"') {
                cur += '"';
                i++;
            } else if (ch === '"') quoted = false;
            else cur += ch;
        } else if (ch === '"') quoted = true;
        else if (ch === ',') {
            out.push(cur);
            cur = '';
        } else cur += ch;
    }
    out.push(cur);
    return out;
}

const num = v => (v === '' || v === undefined ? null : Number(v));

// Loads <path> and, if it exists, <path without .csv>.settings.json. Returns the readings and
// the notes in time order. A note added by hand may have only local_time and sit anywhere in
// the file. Throws on a row without a usable time.
export function loadRecording(path) {
    const rows = parseCsv(readFileSync(path, 'utf8'));
    const settingsPath = path.replace(/\.csv$/i, '') + '.settings.json';
    const settings = existsSync(settingsPath) ? JSON.parse(readFileSync(settingsPath, 'utf8')) : null;
    const offset = Number(settings?.temperatureOffset ?? DEFAULT_OFFSET);

    for (const r of rows) {
        if (r.epoch_ms === '' && r.local_time) r.epoch_ms = String(new Date(r.local_time.replace(' ', 'T')).getTime());
        if (!r.local_time && r.epoch_ms) r.local_time = '0000-00-00 ' + new Date(Number(r.epoch_ms)).toTimeString().slice(0, 8);
    }
    const badTime = rows.filter(r => r.epoch_ms === '' || !Number.isFinite(Number(r.epoch_ms)));
    if (badTime.length) throw new Error(`${badTime.length} row(s) have no usable time, for example: ${JSON.stringify(badTime[0])}`);
    rows.sort((a, b) => Number(a.epoch_ms) - Number(b.epoch_ms));

    const readings = [];
    const notes = [];
    for (const r of rows) {
        const epoch = Number(r.epoch_ms);
        const time = r.local_time.slice(11, 19);
        if (r.note) {
            // idx: the index of the first reading at or after the note
            notes.push({ epoch, time, text: r.note, idx: readings.length });
            continue;
        }
        const pr = num(r.pr);
        const ct = num(r.ct);
        if (pr === null || ct === null) continue;
        readings.push({
            epoch,
            time,
            m: num(r.m),
            ct,
            raw: ct + offset, // the thermocouple as the controller sees it
            pr,
            fl: num(r.fl) ?? 0,
            pw: num(r.pw) ?? 0,
            hp: num(r.hp) ?? 0, // heater duty, % (Heater::getDutyCycle)
            pa: num(r.pa),
        });
    }
    return { readings, notes, offset, settings, settingsPath };
}

export const isOpenNote = t => /^wand (open|partly open)$/.test(t);
export const isClosedNote = t => t === 'wand closed';

// Jug runs: a "wand open" or "wand partly open" note, the next "wand closed" note, and the first
// "jug gained N g" note after it (before the next opening). An opening with no closing is left
// out and counted in `unpaired`.
export function findRuns(notes) {
    const runs = [];
    let opens = 0;
    for (let i = 0; i < notes.length; i++) {
        if (!isOpenNote(notes[i].text)) continue;
        opens++;
        const close = notes.slice(i + 1).find(n => isClosedNote(n.text) || isOpenNote(n.text));
        if (!close || !isClosedNote(close.text)) continue;
        const afterClose = notes.slice(notes.indexOf(close) + 1);
        const nextOpen = afterClose.findIndex(n => isOpenNote(n.text));
        const weighNote = (nextOpen < 0 ? afterClose : afterClose.slice(0, nextOpen)).find(n => /^jug gained /.test(n.text));
        const grams = weighNote ? Number(/jug gained ([\d.]+)/.exec(weighNote.text)?.[1]) : null;
        runs.push({ open: notes[i], close, partly: notes[i].text === 'wand partly open', grams });
    }
    return { runs, unpaired: opens - runs.length };
}

export const median = xs => {
    if (!xs.length) return null;
    const s = [...xs].sort((a, b) => a - b);
    const m = s.length >> 1;
    return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2;
};

export const f = (v, d = 1) => (v === null || v === undefined || Number.isNaN(v) ? '-' : v.toFixed(d));

export const MODE_BREW = 1;

// The pump check (Q6): the pump-check profile (0.4 ml/s, 2 bar limit, 60 s) run with no
// portafilter, and what came out of the group weighed. Each "pump cup gained N g" note goes with
// the last stretch of brew-mode readings with the process running and the pump on that ended in
// the 3 minutes before the note. scale is grams out per ml the pump model counted.
export function findPumpChecks(readings, notes) {
    const checks = [];
    const running = r => r.m === MODE_BREW && r.pa === 1;
    for (const n of notes) {
        const g = /^pump cup gained ([\d.]+) g$/.exec(n.text);
        if (!g) continue;
        const grams = Number(g[1]);
        let end = -1;
        for (let k = Math.min(n.idx, readings.length) - 1; k >= 0 && n.epoch - readings[k].epoch <= 180000; k--) {
            if (running(readings[k]) && readings[k].fl > 0) {
                end = k;
                break;
            }
        }
        if (end < 0) {
            checks.push({ note: n, grams, found: false });
            continue;
        }
        let start = end;
        while (start > 0 && running(readings[start - 1]) && readings[start].epoch - readings[start - 1].epoch <= 2000) start--;
        // Each reading stands for the time until the next one (the last for the usual 0.5 s).
        let ml = 0;
        let maxPr = 0;
        for (let k = start; k <= end; k++) {
            const step = k < end ? Math.min((readings[k + 1].epoch - readings[k].epoch) / 1000, 2) : 0.5;
            ml += readings[k].fl * step;
            maxPr = Math.max(maxPr, readings[k].pr);
        }
        const seconds = (readings[end].epoch - readings[start].epoch) / 1000 + 0.5;
        checks.push({ note: n, grams, found: true, from: readings[start].time, seconds, modelMl: ml, meanFlow: ml / seconds, maxPr, scale: ml > 0 ? grams / ml : null });
    }
    return checks;
}
