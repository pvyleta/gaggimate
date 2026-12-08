#!/usr/bin/env node
// SQ-01 stage 0: record the machine's live status to CSV while steaming.
//
//   node side-quests/SQ-01/record_status.mjs <out.csv> [--host gaggimate.local] [--seconds N]
//
// Listens to evt:status on ws://<host>/ws (a row about every 500 ms) and only listens: it sends
// nothing to the machine. Lines typed while it runs go into the CSV as timestamped notes:
//
//   o          wand open            c          wand closed
//   h          wand partly open     g 31.5     jug gained 31.5 g
//   p 23       pump check: the cup under the group gained 23 g
//   anything else is kept as typed
//
// Next to the CSV it writes <out>.settings.json with the steam-related settings in force. Only
// the keys listed in SETTINGS_KEPT are copied: /api/settings also returns the Wi-Fi passwords.
//
// Needs Node 22 or later (built-in WebSocket). Stop with Ctrl+C.

import { appendFileSync, existsSync, writeFileSync } from 'node:fs';
import { createInterface } from 'node:readline';

const SETTINGS_KEPT = [
    'machineProfileSelection',
    'machineProfileBoard',
    'machineProfileCapabilities',
    'targetSteamTemp',
    'temperatureOffset',
    'pressureOffset',
    'pressureScaling',
    'steamPumpPercentage',
    'steamPumpCutoff',
    'boilerFillActive',
    'startupFillTime',
    'steamFillTime',
    'pumpModelCoeffs',
    'pumpSlipCoeffs',
    'minPumpPower',
    'maxPumpPower',
    'steamPid',
    'heaterCoordinationEnabled',
    'heaterHandoverMs',
];

const COLUMNS = ['epoch_ms', 'local_time', 't_s', 'm', 'ct', 'tt', 'cst', 'pr', 'pt', 'fl', 'tf', 'pw', 'hp', 'wp', 'pa', 'sys', 'note'];
const MODES = ['standby', 'brew', 'steam', 'water', 'grind'];
const SHORTCUTS = { o: 'wand open', c: 'wand closed', h: 'wand partly open' };

function parseArgs(argv) {
    const args = { out: null, host: 'gaggimate.local', seconds: 0 };
    for (let i = 0; i < argv.length; i++) {
        const a = argv[i];
        if (a === '--host') args.host = argv[++i];
        else if (a === '--seconds') args.seconds = Number(argv[++i]);
        else if (a.startsWith('--')) usage(`unknown option ${a}`);
        else if (!args.out) args.out = a;
        else usage(`unexpected argument ${a}`);
    }
    if (!args.out) usage('no output file given');
    if (!Number.isFinite(args.seconds) || args.seconds < 0) usage('--seconds needs a number');
    return args;
}

function usage(problem) {
    console.error(`${problem}\nusage: node record_status.mjs <out.csv> [--host gaggimate.local] [--seconds N]`);
    process.exit(2);
}

const pad = (n, w = 2) => String(n).padStart(w, '0');
const localTime = d =>
    `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}.${pad(d.getMilliseconds(), 3)}`;
const clock = d => localTime(d).slice(11, 19);
const csvField = v => {
    if (v === undefined || v === null) return '';
    const s = String(v);
    return /[",\n]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
};
const fmt = (v, digits) => (typeof v === 'number' ? v.toFixed(digits) : '-');

const args = parseArgs(process.argv.slice(2));
const settingsPath = args.out.replace(/\.csv$/i, '') + '.settings.json';
if (existsSync(args.out)) {
    console.error(`${args.out} exists; pick a new name so no recording is overwritten.`);
    process.exit(1);
}

const started = Date.now();
let rows = 0;
let notes = 0;
let last = null; // last telemetry message
const state = { m: null, sys: null };

function writeRow(fields) {
    const now = new Date();
    const row = { epoch_ms: now.getTime(), local_time: localTime(now), t_s: ((now.getTime() - started) / 1000).toFixed(3), ...fields };
    appendFileSync(args.out, COLUMNS.map(c => csvField(row[c])).join(',') + '\n');
    return now;
}

function note(text) {
    const at = writeRow({ m: state.m, note: text });
    notes++;
    console.log(`  noted ${clock(at)}: ${text}`);
    watchRecovery(text, at.getTime());
}

// After a jug run the boiler needs to recover before the next step: the run sheet waits until
// the pressure is back where it was before the wand opened, then 30 s more. This says when.
// fit_budget.mjs finds the recovery in the readings by itself; this only paces the owner.
const RECOVERED_BAR = 0.08; // about 0.3 °C of water temperature at 5 bar
const SETTLE_MS = 30000;
const GIVE_UP_MS = 180000;
const recentPr = [];
let recovery = null; // { prBefore, phase: 'open' | 'recovering' | 'settling', at }

function watchRecovery(text, now) {
    if (text === 'wand open' || text === 'wand partly open') {
        const sorted = [...recentPr].sort((a, b) => a - b);
        recovery = sorted.length ? { prBefore: sorted[sorted.length >> 1], phase: 'open', at: now } : null;
    } else if (text === 'wand closed' && recovery?.phase === 'open') {
        recovery = { ...recovery, phase: 'recovering', at: now };
        console.log(`  waiting for the pressure to come back to ${recovery.prBefore.toFixed(2)} bar`);
    }
}

function checkRecovery(pr, now) {
    if (state.m !== 2) {
        recovery = null;
        recentPr.length = 0;
        return;
    }
    recentPr.push(pr);
    if (recentPr.length > 10) recentPr.shift();
    if (!recovery || recovery.phase === 'open') return;
    if (recovery.phase === 'recovering') {
        if (now - recovery.at >= 5000 && pr >= recovery.prBefore - RECOVERED_BAR) {
            console.log(`  ${clock(new Date(now))}: pressure back to ${pr.toFixed(2)} bar; wait 30 s more`);
            recovery = { ...recovery, phase: 'settling', at: now };
        } else if (now - recovery.at > GIVE_UP_MS) {
            console.log(
                `  ${clock(new Date(now))}: pressure still ${pr.toFixed(2)} bar, ${recovery.prBefore.toFixed(2)} before the run, ` +
                    '3 minutes after closing: go on anyway, and tell the agent',
            );
            recovery = null;
        }
    } else if (now - recovery.at >= SETTLE_MS) {
        console.log(`  ${clock(new Date(now))}: ready for the next step`);
        recovery = null;
    }
}

writeFileSync(args.out, COLUMNS.join(',') + '\n');

// The settings in force, filtered. A failure here is reported but does not stop the recording.
try {
    const res = await fetch(`http://${args.host}/api/settings`, { signal: AbortSignal.timeout(5000) });
    const all = await res.json();
    const kept = { readAt: localTime(new Date()), host: args.host };
    for (const k of SETTINGS_KEPT) if (k in all) kept[k] = all[k];
    writeFileSync(settingsPath, JSON.stringify(kept, null, 2) + '\n');
    console.log(`settings -> ${settingsPath}`);
} catch (e) {
    console.warn(`could not read /api/settings (${e.message}); recording without the settings file`);
}

let ws = null;
let stopping = false;
let connectedOnce = false;
let linkDown = false;

function connect() {
    ws = new WebSocket(`ws://${args.host}/ws`);
    ws.addEventListener('open', () => {
        if (linkDown) note('[recorder] link back');
        else if (!connectedOnce) console.log(`connected to ws://${args.host}/ws, recording to ${args.out}`);
        connectedOnce = true;
        linkDown = false;
    });
    ws.addEventListener('message', ev => {
        if (typeof ev.data !== 'string') return;
        let msg;
        try {
            msg = JSON.parse(ev.data);
        } catch {
            return;
        }
        if (msg.tp !== 'evt:status') return;
        // Slow part (sent on change and every 10 s): mode and system state.
        if ('m' in msg) state.m = msg.m;
        if (msg.sys && 's' in msg.sys) state.sys = msg.sys.s;
        // Fast part (every 500 ms): live readings. One CSV row each.
        if (!('ct' in msg)) return;
        last = msg;
        const at = writeRow({
            m: state.m,
            ct: msg.ct,
            tt: msg.tt,
            cst: msg.cst,
            pr: msg.pr,
            pt: msg.pt,
            fl: msg.fl,
            tf: msg.tf,
            pw: msg.pw,
            hp: msg.hp,
            wp: msg.wp,
            pa: msg.process ? msg.process.a : '',
            sys: state.sys,
        });
        rows++;
        if (typeof msg.pr === 'number') checkRecovery(msg.pr, at.getTime());
    });
    ws.addEventListener('close', () => {
        if (stopping) return;
        if (!linkDown) {
            if (connectedOnce) note('[recorder] link lost');
            else console.warn(`cannot reach ws://${args.host}/ws yet; retrying every 2 s`);
        }
        linkDown = true;
        setTimeout(connect, 2000);
    });
    ws.addEventListener('error', () => {}); // a close event follows
}

connect();

const ticker = setInterval(() => {
    if (!last) return;
    const mode = MODES[state.m] ?? state.m;
    // The steam pump assist starts once the boiler is within 5 °C of the steam target and
    // stops 10 minutes later, or when steam mode is left.
    const assist = state.m === 2 ? (last.process?.a === 1 ? '  assist on' : '  assist off') : '';
    console.log(
        `${clock(new Date())}  ${String(mode).padEnd(7)}  ct ${fmt(last.ct, 1)}  pr ${fmt(last.pr, 2)} bar  ` +
            `fl ${fmt(last.fl, 2)} ml/s  pw ${fmt(last.pw, 0)}%  hp ${fmt(last.hp, 0)}%${assist}  rows ${rows}`,
    );
}, 5000);

const rl = createInterface({ input: process.stdin });
rl.on('line', line => {
    const text = line.trim();
    if (!text) return;
    const g = /^g\s+([\d.,]+)$/i.exec(text);
    const p = /^p\s+([\d.,]+)$/i.exec(text);
    if (g) note(`jug gained ${g[1].replace(',', '.')} g`);
    else if (p) note(`pump cup gained ${p[1].replace(',', '.')} g`);
    else note(SHORTCUTS[text.toLowerCase()] ?? text);
});

function stop() {
    if (stopping) return;
    stopping = true;
    clearInterval(ticker);
    rl.close();
    if (ws) ws.close();
    const secs = ((Date.now() - started) / 1000).toFixed(0);
    console.log(`\nstopped after ${secs} s: ${rows} readings and ${notes} notes in ${args.out}`);
    process.exit(0);
}

process.on('SIGINT', stop);
if (args.seconds > 0) setTimeout(stop, args.seconds * 1000);
