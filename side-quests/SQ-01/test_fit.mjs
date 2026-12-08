#!/usr/bin/env node
// SQ-01: test fit_budget.mjs on simulated sessions from boilers with different constants.
//
//   node side-quests/SQ-01/test_fit.mjs [--keep]
//
// Each case runs simulate_session.mjs, then the fit, and compares with the simulation's truth.
// A case fails if the stage 1 verdict is not PASS, if a fully open run's leave-one-out estimate
// is off its true steam by more than 15 %, or if the fitted heater power is off by more than 10 %.
// With a pump check in the session (the run sheet's step 2), the water missing at the end of
// each steam session must also be within 5 g of the truth. Without one it is only printed: a
// pump that gives less than its model says (risk R3) shifts it, and nothing else in the
// recording can show that. Exit code 1 if a case fails. --keep leaves the files in the
// temporary folder.

import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { analyse } from './fit_budget.mjs';
import { loadRecording } from './recording.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const keep = process.argv.includes('--keep');
const dir = mkdtempSync(join(tmpdir(), 'sq01-test-'));

const CASES = [
    { name: 'base', args: [] },
    { name: 'seed 2', args: ['--seed', '2'] },
    { name: 'seed 3', args: ['--seed', '3'] },
    { name: '1100 W', args: ['--watts', '1100', '--seed', '4'] },
    { name: '1450 W', args: ['--watts', '1450', '--seed', '5'] },
    { name: 'heavy metal', args: ['--set', 'Cm=1100', '--seed', '6'] },
    { name: 'slow link', args: ['--set', 'G=25', '--seed', '7'] },
    { name: 'leaky', args: ['--set', 'k=1.6', '--seed', '8'] },
    { name: 'small boiler', args: ['--set', 'mw0=90', '--set', 'valveOpen=0.45', '--seed', '9'] },
    { name: 'pump at 70 %', args: ['--pump-scale', '0.7', '--seed', '10'] },
    { name: '70 %, no check', args: ['--pump-scale', '0.7', '--seed', '10', '--no-pump-check'] },
];

const pct = v => `${v >= 0 ? '+' : ''}${(v * 100).toFixed(0)}%`;
let failures = 0;
console.log('case           W true  W fit        worst run (left out)   steam out vs truth per session    missing per session (est / true)');
for (const c of CASES) {
    const csv = join(dir, `${c.name.replace(/\W+/g, '_')}.csv`);
    execFileSync(process.execPath, [join(here, 'simulate_session.mjs'), csv, ...c.args], { stdio: 'pipe' });
    const truth = JSON.parse(readFileSync(csv.replace(/\.csv$/, '.truth.json'), 'utf8'));
    const res = analyse(loadRecording(csv));
    const problems = [];
    if (!res.pass) problems.push('stage 1 verdict not PASS');
    const Werr = (res.W - truth.constants.W) / truth.constants.W;
    if (Math.abs(Werr) > 0.1) problems.push(`W off by ${pct(Werr)}`);
    let worst = 0;
    for (const it of res.weighed) {
        const t = truth.runs.find(r => Math.abs(toS(r.open) - toS(it.rw.run.open.time)) <= 2);
        if (!t) {
            problems.push(`no true run near ${it.rw.run.open.time}`);
            continue;
        }
        const e = (it.estLoo - t.steam_g) / t.steam_g;
        if (Math.abs(e) > Math.abs(worst)) worst = e;
        if (Math.abs(e) > 0.15) problems.push(`run ${it.rw.run.open.time} off its true steam by ${pct(e)}`);
    }
    const missing = res.sessions.map((s, k) => `${s.missing.toFixed(0)} / ${truth.sessions[k]?.missingAtExit_g.toFixed(0) ?? '-'} g`).join(', ');
    if (truth.pumpCheck) {
        res.sessions.forEach((s, k) => {
            const t = truth.sessions[k]?.missingAtExit_g;
            if (t === undefined || Math.abs(s.missing - t) > 5) problems.push(`session ${k + 1} missing ${s.missing.toFixed(1)} g, truth ${t ?? '-'} g`);
        });
    }
    const steamTrue = sessionSteam(truth);
    const steamEst = res.sessions.map(s => s.steam);
    const steamCmp = steamEst.map((v, k) => (steamTrue[k] ? pct((v - steamTrue[k]) / steamTrue[k]) : '-')).join(', ');
    console.log(
        `${c.name.padEnd(14)} ${String(truth.constants.W).padStart(5)}  ${res.W.toFixed(0).padStart(5)} ${pct(Werr).padStart(5)}  ` +
            `${pct(worst).padStart(12)}           ${steamCmp.padEnd(32)}  ${missing}` +
            (problems.length ? `\n    FAIL: ${problems.join('; ')}` : ''),
    );
    if (problems.length) failures++;
}

// True steam per session: the runs that opened between the session's entry and exit.
function sessionSteam(truth) {
    return truth.sessions.map(s => truth.runs.filter(r => toS(r.open) >= toS(s.enter) && (!s.exit || toS(r.open) < toS(s.exit))).reduce((a, r) => a + r.steam_g, 0));
}
function toS(hms) {
    const [h, m, s] = hms.split(':').map(Number);
    return h * 3600 + m * 60 + s;
}

if (keep) console.log(`\nfiles kept in ${dir}`);
else rmSync(dir, { recursive: true, force: true });
console.log(failures ? `\n${failures} of ${CASES.length} cases failed` : `\nall ${CASES.length} cases passed`);
process.exit(failures ? 1 : 0);
