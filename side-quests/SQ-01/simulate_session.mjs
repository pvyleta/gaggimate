#!/usr/bin/env node
// SQ-01: a simulated steam session, following the run sheet, in record_status.mjs's format.
// It tests check_recording.mjs and fit_budget.mjs before a real recording exists.
//
//   node side-quests/SQ-01/simulate_session.mjs <out.csv> [--seed N] [--watts W] [--pump-scale k]
//                                               [--no-pump-check]
//                                               [--set name=value ...]   (any constant in K below)
//
// Writes <out>.csv, <out>.settings.json, and <out>.truth.json with the model's constants and the
// steam that really left in each jug run.
//
// The model has two heat stores, where fit_budget.mjs assumes one: the boiler metal (heated by
// the element, read by the thermocouple, loses heat to the room) and the water (takes heat from
// the metal through a conductance, boils off through the wand, takes the pump's cold water).
// The pressure is the water's saturation pressure. So the fit is tested on a boiler that does
// not follow its own model exactly, as the real one will not. The constants are guesses of the
// right size for a Gaggia Classic, not measurements.

import { writeFileSync } from 'node:fs';
import { gaugeFromTSat, hfg, CP_WATER } from './steam_table.mjs';

const args = { out: null, seed: 1, watts: 1250, pumpScale: 1, pumpCheck: true, set: {} };
const argv = process.argv.slice(2);
for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--seed') args.seed = Number(argv[++i]);
    else if (argv[i] === '--watts') args.watts = Number(argv[++i]);
    else if (argv[i] === '--pump-scale') args.pumpScale = Number(argv[++i]);
    else if (argv[i] === '--no-pump-check') args.pumpCheck = false;
    else if (argv[i] === '--set') {
        const [k, v] = argv[++i].split('=');
        args.set[k] = Number(v);
    }
    else if (!args.out) args.out = argv[i];
    else {
        console.error(`unexpected argument ${argv[i]}`);
        process.exit(2);
    }
}
if (!args.out || !/\.csv$/i.test(args.out)) {
    console.error('usage: node simulate_session.mjs <out.csv> [--seed N] [--watts W] [--pump-scale k]');
    process.exit(2);
}

// --- the boiler -------------------------------------------------------------------------------

const K = {
    W: args.watts, // heater at full duty, W
    Cm: 700, // metal heat capacity, J/K
    G: 50, // metal to water, W/K
    k: 0.9, // metal to room, W/K
    mw0: 120, // water at the start, g
    Troom: 20, // room and tank water, °C
    valveOpen: 0.55, // steam out = valve * sqrt(gauge bar), g/s
    valvePartly: 0.15,
    assistFlow: 0.4, // pump assist as the pump model reports it, ml/s
    pumpScale: args.pumpScale, // water the pump really delivers / what the model reports, at low power
    refillScale: 1, // the same at full power
    refillFlow: 8, // full-power refill after steam, ml/s, for steamFillTime
    steamFillS: 1,
    offset: 8,
    steamTarget: 155,
    brewTarget: 93,
};
for (const [k, v] of Object.entries(args.set)) {
    if (!(k in K) || !Number.isFinite(v)) {
        console.error(`--set: unknown constant or bad value: ${k}=${v}`);
        process.exit(2);
    }
    K[k] = v;
}

let seed = args.seed >>> 0 || 1;
function rand() {
    seed = (seed + 0x6d2b79f5) >>> 0;
    let t = seed;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const gauss = () => Math.sqrt(-2 * Math.log(rand() + 1e-12)) * Math.cos(2 * Math.PI * rand());

const s = {
    t: 0,
    Tm: 101,
    Tw: 98,
    mw: K.mw0,
    mode: 1,
    wand: 0, // valve coefficient now open
    integ: 0.1, // heater PI integrator
    u: 0,
    assistStart: null, // t at which the steam process started, this steam session
    everProcess: false,
    refillLeft: 0,
    checkLeft: 0, // s of the pump check still to run
    checkOut: 0, // g that came out of the group in the pump check
    steamOut: 0, // g, running total of steam that left
    pumpIn: 0, // g, running total of water the pump really put in
};

const DT = 0.05;
function physics() {
    const raw = s.Tm;
    const target = (s.mode === 2 ? K.steamTarget : K.brewTarget) + K.offset;
    const e = target - raw;
    const pOut = 0.1 * e;
    // Integrate only while the output is not pinned (anti-windup), as a tuned PID would.
    if (pOut + s.integ > 0 && pOut + s.integ < 1) s.integ = Math.min(1, Math.max(0, s.integ + 0.004 * e * DT));
    s.u = Math.min(1, Math.max(0, pOut + s.integ));

    const gauge = s.Tw > 100 ? gaugeFromTSat(s.Tw) : 0;
    const steam = s.wand > 0 && gauge > 0 ? s.wand * Math.sqrt(gauge) : 0;
    let pumpReported = 0;
    let pump = 0;
    let through = false; // pump check: the water passes through the full boiler and out of the group
    if (s.refillLeft > 0) {
        pumpReported = K.refillFlow;
        pump = pumpReported * K.refillScale;
        s.refillLeft -= DT;
    } else if (s.checkLeft > 0) {
        pumpReported = K.assistFlow;
        pump = pumpReported * K.pumpScale;
        through = true;
        s.checkLeft -= DT;
        s.checkOut += pump * DT;
    } else if (assistActive() && gauge < 2) {
        pumpReported = K.assistFlow;
        pump = pumpReported * K.pumpScale;
    }

    const toWater = K.G * (s.Tm - s.Tw);
    s.Tm += ((K.W * s.u - toWater - K.k * (s.Tm - K.Troom)) / K.Cm) * DT;
    s.Tw += ((toWater - steam * hfg(s.Tw) - pump * CP_WATER * (s.Tw - K.Troom)) / (s.mw * CP_WATER)) * DT;
    s.mw += ((through ? 0 : pump) - steam) * DT;
    s.steamOut += steam * DT;
    s.pumpIn += (through ? 0 : pump) * DT;
    s.t += DT;
    if (s.mode === 2 && s.assistStart === null && s.Tm - K.offset + 5 > K.steamTarget) {
        s.assistStart = s.t;
        s.everProcess = true;
    }
    return { gauge, pumpReported };
}
const assistActive = () => s.mode === 2 && s.assistStart !== null && s.t - s.assistStart < 600;

// --- the recording ----------------------------------------------------------------------------

const COLUMNS = ['epoch_ms', 'local_time', 't_s', 'm', 'ct', 'tt', 'cst', 'pr', 'pt', 'fl', 'tf', 'pw', 'hp', 'wp', 'pa', 'sys', 'note'];
const t0 = new Date('2026-12-07T10:00:00').getTime();
const pad = (n, w = 2) => String(n).padStart(w, '0');
const localTime = ms => {
    const d = new Date(ms);
    return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}.${pad(d.getMilliseconds(), 3)}`;
};
const rows = [];
const stamp = t => ({ epoch_ms: Math.round(t0 + t * 1000), local_time: localTime(t0 + t * 1000), t_s: t.toFixed(3) });

let nextSample = 0;
function advance(seconds) {
    const end = s.t + seconds;
    while (s.t < end - 1e-9) {
        const { gauge, pumpReported } = physics();
        if (s.t >= nextSample) {
            nextSample += 0.5 + (rand() - 0.5) * 0.04;
            const pr = Math.max(0, gauge + 0.015 * gauss());
            const pa = s.refillLeft > 0 || s.checkLeft > 0 || assistActive() ? 1 : s.everProcess ? 0 : '';
            rows.push({
                ...stamp(s.t),
                m: s.mode,
                ct: (s.Tm + 0.15 * gauss() - K.offset).toFixed(3),
                tt: s.mode === 2 ? K.steamTarget : K.brewTarget,
                cst: 0,
                pr: pr.toFixed(3),
                pt: assistActive() || s.checkLeft > 0 ? 2 : 0,
                fl: pumpReported.toFixed(3),
                tf: assistActive() || s.checkLeft > 0 ? K.assistFlow : 0,
                pw: pumpReported >= K.refillFlow ? 100 : pumpReported > 0 ? 4 : 0,
                hp: (s.u * 100).toFixed(3),
                pa,
                sys: 'ready',
            });
        }
    }
}
function advanceUntil(cond, maxS) {
    const end = s.t + maxS;
    while (!cond() && s.t < end) advance(0.5);
    if (!cond()) throw new Error(`simulation: condition not met within ${maxS} s`);
}
// The owner types a note within about a second of the event.
const note = text => rows.push({ ...stamp(Math.max(0, s.t + (rand() - 0.5) * 1.4)), m: s.mode, note: text });

const truthRuns = [];
const truthSessions = [];
let twBeforeRun = null;
function jugRun(seconds, partly) {
    twBeforeRun = s.Tw;
    const before = s.steamOut;
    const at = s.t;
    note(partly ? 'wand partly open' : 'wand open');
    s.wand = partly ? K.valvePartly : K.valveOpen;
    advance(seconds);
    s.wand = 0;
    note('wand closed');
    const steam = s.steamOut - before;
    const weighed = Math.round(steam + 0.7 * gauss());
    advance(8);
    note(`jug gained ${weighed} g`);
    truthRuns.push({ open: localTime(t0 + at * 1000).slice(11, 19), seconds, partly, steam_g: +steam.toFixed(2), weighed_g: weighed });
}
// The run sheet: wait until the pressure is back where it was before the run, then 30 s more.
function recover() {
    advanceUntil(() => s.Tw >= twBeforeRun - 0.3, 300);
    advance(30);
}
function setMode(m) {
    const stamp = localTime(t0 + s.t * 1000).slice(11, 19);
    if (s.mode === 2 && m !== 2) {
        s.refillLeft = K.steamFillS; // BoilerFillPlugin
        Object.assign(truthSessions[truthSessions.length - 1], { exit: stamp, missingAtExit_g: +(truthSessions[truthSessions.length - 1].water_g - s.mw).toFixed(1) });
    }
    if (m === 2) {
        s.assistStart = null;
        truthSessions.push({ enter: stamp, water_g: +s.mw.toFixed(1) });
    }
    s.mode = m;
}

// The run sheet.
advance(60); // warm, brew mode
let pumpCheck = null;
if (args.pumpCheck) {
    // The pump-check profile: 0.4 ml/s for 120 s, no portafilter, the cup weighed after.
    s.checkLeft = 120;
    s.everProcess = true;
    advance(120);
    advance(10);
    pumpCheck = { modelMl: 120 * K.assistFlow, out_g: +s.checkOut.toFixed(2), weighed_g: Math.round(s.checkOut + 0.5 * gauss()) };
    note(`pump cup gained ${pumpCheck.weighed_g} g`);
    advance(20);
}
setMode(2); // session A
advanceUntil(() => s.assistStart !== null, 300);
const waterAtSteamA = s.mw;
advance(240); // idle run
jugRun(30, false);
recover();
jugRun(60, false);
recover();
setMode(1);
advance(30);
const waterAfterA = s.mw;
setMode(2); // session B
advanceUntil(() => s.assistStart !== null, 300);
advance(20);
jugRun(90, false);
recover();
jugRun(60, true);
recover();
setMode(1);
advance(30);

rows.sort((a, b) => a.epoch_ms - b.epoch_ms);
const csv = (v => (v === undefined || v === null ? '' : /[",\n]/.test(String(v)) ? `"${String(v).replace(/"/g, '""')}"` : String(v)));
writeFileSync(args.out, [COLUMNS.join(','), ...rows.map(r => COLUMNS.map(c => csv(r[c])).join(','))].join('\n') + '\n');
const base = args.out.replace(/\.csv$/i, '');
writeFileSync(
    `${base}.settings.json`,
    JSON.stringify({ simulated: true, temperatureOffset: String(K.offset), steamPumpPercentage: 4, steamPumpCutoff: 2, steamFillTime: K.steamFillS }, null, 2) + '\n',
);
const idleLossW = K.k * (K.steamTarget + K.offset - K.Troom);
const truth = {
    seed: args.seed,
    constants: K,
    lumpedHeatCapacityJperK: Math.round(K.Cm + K.mw0 * CP_WATER),
    idleLossW: +idleLossW.toFixed(1),
    pumpCheck,
    runs: truthRuns,
    sessions: truthSessions,
    water_g: { start: K.mw0, steamA: +waterAtSteamA.toFixed(1), afterA: +waterAfterA.toFixed(1), end: +s.mw.toFixed(1) },
    steamOut_g: +s.steamOut.toFixed(1),
    pumpIn_g: +s.pumpIn.toFixed(1),
};
writeFileSync(`${base}.truth.json`, JSON.stringify(truth, null, 2) + '\n');
console.log(`${rows.length} rows, ${(s.t / 60).toFixed(1)} min simulated -> ${args.out}`);
console.log(`truth: W ${K.W}, C ${truth.lumpedHeatCapacityJperK} J/K, idle loss ${truth.idleLossW} W at the metal`);
for (const r of truthRuns) console.log(`  ${r.open}  ${r.seconds} s${r.partly ? ' partly' : ''}: steam ${r.steam_g} g, weighed ${r.weighed_g} g`);
console.log(`  water ${truth.water_g.start} g -> ${truth.water_g.end} g`);
