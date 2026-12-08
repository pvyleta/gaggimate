#!/usr/bin/env node
// SQ-01 stage 0: check a recording made by record_status.mjs against the stage's done-when.
//
//   node side-quests/SQ-01/check_recording.mjs <recording.csv>
//
// Prints the modes and notes in time order, one line per jug run (from the "wand open" /
// "wand closed" notes and the "jug gained" note after them), the refill after steam, and a
// table of pressure against the raw thermocouple with the wand closed. It ends with the two
// done-when checks: three jug runs with a weight, and pressure that follows the temperature (R5).
// It fits nothing: that is stage 1.

import { tSatFromGauge } from './steam_table.mjs';
import { MODES, MODE_STEAM, findPumpChecks, findRuns, loadRecording, median, f } from './recording.mjs';

const ranks = xs => {
    const order = xs.map((x, i) => [x, i]).sort((a, b) => a[0] - b[0]);
    const r = new Array(xs.length);
    for (let i = 0; i < order.length; ) {
        let j = i;
        while (j + 1 < order.length && order[j + 1][0] === order[i][0]) j++;
        for (let k = i; k <= j; k++) r[order[k][1]] = (i + j) / 2;
        i = j + 1;
    }
    return r;
};
function spearman(xs, ys) {
    if (xs.length < 3) return null;
    const rx = ranks(xs);
    const ry = ranks(ys);
    const mean = a => a.reduce((s, v) => s + v, 0) / a.length;
    const mx = mean(rx);
    const my = mean(ry);
    let sxy = 0;
    let sxx = 0;
    let syy = 0;
    for (let i = 0; i < rx.length; i++) {
        sxy += (rx[i] - mx) * (ry[i] - my);
        sxx += (rx[i] - mx) ** 2;
        syy += (ry[i] - my) ** 2;
    }
    return sxx && syy ? sxy / Math.sqrt(sxx * syy) : null;
}

// Integral of a column over time (trapezoid), between two indices of the readings.
function integrate(readings, key, from, to) {
    let sum = 0;
    for (let i = from + 1; i <= to; i++) {
        const dt = (readings[i].epoch - readings[i - 1].epoch) / 1000;
        if (dt > 2) continue; // a gap in the recording: do not bridge it
        sum += ((readings[i][key] + readings[i - 1][key]) / 2) * dt;
    }
    return sum;
}

// --- load ---------------------------------------------------------------------------------

const path = process.argv[2];
if (!path) {
    console.error('usage: node check_recording.mjs <recording.csv>');
    process.exit(2);
}
let recording;
try {
    recording = loadRecording(path);
} catch (e) {
    console.error(e.message);
    process.exit(1);
}
const { readings, notes, offset, settings, settingsPath } = recording;
if (!settings) console.log(`(no ${settingsPath}; assuming temperatureOffset ${offset})`);
if (!readings.length) {
    console.error('no readings in this file');
    process.exit(1);
}

const first = readings[0];
const lastR = readings[readings.length - 1];
const gaps = [];
for (let i = 1; i < readings.length; i++) {
    const dt = (readings[i].epoch - readings[i - 1].epoch) / 1000;
    if (dt > 2) gaps.push({ at: readings[i - 1].time, dt });
}

console.log(`${path}`);
console.log(
    `  ${first.time} to ${lastR.time}, ${f((lastR.epoch - first.epoch) / 1000, 0)} s, ${readings.length} readings, ` +
        `${notes.length} notes, temperature offset ${offset} °C`,
);
if (gaps.length) {
    const worst = gaps.reduce((a, b) => (b.dt > a.dt ? b : a));
    console.log(`  ${gaps.length} gap(s) over 2 s in the readings; longest ${f(worst.dt)} s after ${worst.at}`);
}

// --- timeline: modes, steam assist on/off, notes --------------------------------------------

console.log('\nTimeline');
const events = [];
for (let i = 0; i < readings.length; i++) {
    const r = readings[i];
    const p = readings[i - 1];
    if (!p || p.m !== r.m) events.push({ epoch: r.epoch, time: r.time, text: `mode ${MODES[r.m] ?? r.m}` });
    if (r.m === MODE_STEAM && p && p.m === MODE_STEAM && (p.pa === 1) !== (r.pa === 1))
        events.push({ epoch: r.epoch, time: r.time, text: r.pa === 1 ? 'steam pump assist on' : 'steam pump assist off' });
}
for (const n of notes) events.push({ epoch: n.epoch, time: n.time, text: `note: ${n.text}` });
events.sort((a, b) => a.epoch - b.epoch);
for (const e of events) console.log(`  ${e.time}  ${e.text}`);

// --- jug runs -------------------------------------------------------------------------------

const { runs, unpaired } = findRuns(notes);

console.log('\nJug runs (from the wand notes)');
if (!runs.length) console.log('  none: type o / c / g <grams> into the recorder, or add the times by hand');
for (const run of runs) {
    const from = Math.min(run.open.idx, readings.length - 1);
    const to = Math.max(from, Math.min(run.close.idx, readings.length) - 1);
    const span = readings.slice(from, to + 1);
    const secs = (run.close.epoch - run.open.epoch) / 1000;
    const pumped = integrate(readings, 'fl', from, to);
    const heat = median(span.map(r => r.hp));
    const prMin = Math.min(...span.map(r => r.pr));
    console.log(
        `  ${run.open.time}  ${f(secs, 0).padStart(3)} s${run.partly ? ' partly open' : ''}  ` +
            `pressure ${f(span[0]?.pr, 2)} -> min ${f(prMin, 2)} bar  heater median ${f(heat, 0)}%  ` +
            `pump model ${f(pumped, 1)} ml  jug ${run.grams === null ? 'no weight noted' : `+${run.grams} g`}`,
    );
}

// --- refill after steam ---------------------------------------------------------------------

console.log('\nAfter steam (pump within 15 s of leaving steam mode)');
let refills = 0;
for (let i = 1; i < readings.length; i++) {
    if (!(readings[i - 1].m === MODE_STEAM && readings[i].m !== MODE_STEAM)) continue;
    let j = i;
    while (j + 1 < readings.length && readings[j + 1].epoch - readings[i].epoch < 15000) j++;
    const on = readings.slice(i, j + 1).filter(r => r.fl > 0);
    console.log(
        `  ${readings[i].time}  to ${MODES[readings[i].m]}: pump ran for about ${f(on.length * 0.5, 1)} s, ` +
            `pump model ${f(integrate(readings, 'fl', i, j), 1)} ml`,
    );
    refills++;
}
if (!refills) console.log('  steam mode was not left during this recording');

// --- pump check (Q6, optional) ----------------------------------------------------------------

console.log('\nPump check (Q6, optional: the pump-check profile with no portafilter)');
const checks = findPumpChecks(readings, notes);
for (const c of checks) {
    if (!c.found) {
        console.log(`  ${c.note.time}  cup +${c.grams} g, but no brew with the pump on in the 3 minutes before the note`);
        continue;
    }
    console.log(
        `  ${c.from}  ${f(c.seconds, 0)} s, pump model ${f(c.meanFlow, 2)} ml/s on average, ${f(c.modelMl, 1)} ml in all; ` +
            `cup +${c.grams} g: the pump gave ${f(c.scale * 100, 0)} % of its model; highest pressure ${f(c.maxPr, 2)} bar`,
    );
    if (c.maxPr > 0.5) console.log('    the pressure rose above 0.5 bar: was a portafilter in?');
}
if (!checks.length) console.log('  none: type p <grams> after the pump check');

// --- R5: pressure against temperature with the wand closed ----------------------------------

const openSpans = runs.map(r => [r.open.epoch, r.close.epoch + 20000]); // and 20 s of recovery
const unpairedOpen = unpaired > 0;
const closed = readings.filter(
    r => r.m === MODE_STEAM && r.raw >= 100 && !openSpans.some(([a, b]) => r.epoch >= a && r.epoch <= b),
);
console.log('\nWand closed in steam mode: pressure against the raw thermocouple');
console.log('  raw °C    readings  pressure bar  water °C from pressure  raw minus water');
const bins = new Map();
for (const r of closed) {
    const b = Math.floor(r.raw / 5) * 5;
    if (!bins.has(b)) bins.set(b, []);
    bins.get(b).push(r);
}
for (const b of [...bins.keys()].sort((x, y) => x - y)) {
    const rs = bins.get(b);
    const pr = median(rs.map(r => r.pr));
    const tw = tSatFromGauge(pr);
    const gap = median(rs.map(r => r.raw - tSatFromGauge(r.pr)));
    console.log(
        `  ${String(b).padStart(3)}-${String(b + 5).padEnd(3)}  ${String(rs.length).padStart(8)}  ${f(pr, 2).padStart(12)}  ` +
            `${f(tw).padStart(22)}  ${f(gap).padStart(15)}`,
    );
}
if (!closed.length) console.log('  no steam-mode readings with the thermocouple at 100 °C or more');

// --- done-when ------------------------------------------------------------------------------

const rho = spearman(
    closed.map(r => r.raw),
    closed.map(r => r.pr),
);
const hot = closed.filter(r => r.raw >= 140);
const hotPr = median(hot.map(r => r.pr));
const fullRuns = runs.filter(r => !r.partly && r.grams !== null);
const r5 = rho !== null && rho >= 0.7 && hotPr !== null && hotPr >= 1;

console.log('\nStage 0 done-when');
console.log(`  ${fullRuns.length >= 3 ? 'PASS' : 'NOT YET'}  fully open jug runs with a weight: ${fullRuns.length} of 3`);
console.log(
    `  ${r5 ? 'PASS' : 'NOT YET'}  pressure follows the temperature with the wand closed (R5): ` +
        `rank correlation ${f(rho, 2)}, median pressure ${f(hotPr, 2)} bar with the thermocouple at 140 °C or more`,
);
if (unpairedOpen) console.log('  note: a "wand open" note has no "wand closed" after it; those readings count as closed');
