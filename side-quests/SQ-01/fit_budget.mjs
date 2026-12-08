#!/usr/bin/env node
// SQ-01 stage 1: fit the steam energy budget to a recording and test it against the jug weights.
//
//   node side-quests/SQ-01/fit_budget.mjs <recording.csv> [--watts 1360] [--room 20]
//                                          [--pump-scale k] [--csv]
//
// The budget (quest file, section 3.2), per reading:
//
//   Tw         = T_sat(pr)                              water temperature from the pressure
//   steam_out  = ( W*u - L*(Tw - T_room) - C*dTw/dt - pump_in*cp*(Tw - T_in) ) / h_fg(Tw)
//
// with u the heater duty (hp / 100), W the heater at full duty, L the heat lost to the room per
// kelvin, C the heat capacity of the water and metal, pump_in the pump model's flow (fl).
//
// 1. Idle fit. With the wand closed in steam mode nothing leaves, so steam_out = 0. Over windows
//    of --window seconds that gives  integral(u) = (L/W)*integral(Tw - T_room) + (C/W)*change(Tw)
//    (plus the pump term), solved for L/W and C/W by least squares. The idle readings alone
//    cannot give W itself.
// 2. Jug runs. Summed over a run, steam_out is W*A - B, with A and B known from step 1. W is the
//    value that best matches the weights. Each run is also predicted with W fitted to the other
//    runs only (leave one out), so no run checks itself: that is the stage 1 done-when, every
//    fully open run within 15 % of its weight. The sum runs from the opening until the boiler
//    is back to the water temperature it had before (plus --settle seconds), which lets the heat
//    held in the metal during the run find its way back; the sum to the closing only is shown
//    too, as a live estimate would see it.
// 3. Per steam session: the estimated steam out, the pump's water in, the water missing when
//    steam mode ends, and the refill after it. And the quest's 3.4 gap (raw thermocouple minus
//    Tw) by heater duty, with the wand closed. --csv writes <name>.fit.csv with the estimate for
//    each reading, for plotting.
//
// The heater wattage (--watts) is only a starting point: the jug runs set W.
//
// The pump's water in steam mode is the pump model's flow times the pump scale: what the pump
// check (Q6) measured if the recording has one, --pump-scale if given, else 1. Brew-mode flows,
// such as the full-power refill after steam, keep the model's figure: the check measures the
// pump at the assist's low power only.

import { writeFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
import { tSatFromGauge, hfg, CP_WATER } from './steam_table.mjs';
import { MODES, MODE_STEAM, findPumpChecks, findRuns, isClosedNote, isOpenNote, loadRecording, median, f } from './recording.mjs';

export const DEFAULTS = {
    watts: 1360, // starting value only (CalibrationTab.jsx default for a Gaggia Classic)
    room: 20, // room temperature, °C
    tankWater: null, // tank water temperature, °C; defaults to room
    minPr: 0.3, // bar: below this with the wand closed the water is taken as not boiling
    window: 30, // s, idle fit windows
    steady: 1, // K: an idle window whose Tw changed less than this is steady
    idleSettle: 10, // s after closing the wand before readings count as idle
    recoverTol: 0.3, // K: the boiler has recovered when Tw is back within this of its value before the run
    settle: 20, // s added after recovery
    maxGap: 2, // s: a longer step between readings is a gap and is not bridged
    tolerance: 0.15, // the done-when: every fully open run within 15 %
    pumpScale: null, // water the pump gives / what its model says, at the assist's low power; null: from the pump check, else 1
    pumpScaleRange: [0.5, 1.3], // a pump check outside this is reported and not used
};

// --- readings to samples ------------------------------------------------------------------------

export function prepare(rec, o) {
    const r0 = rec.readings[0]?.epoch ?? 0;
    const tin = o.tankWater ?? o.room;
    const wandNotes = rec.notes.filter(n => isOpenNote(n.text) || isClosedNote(n.text));
    let w = 0;
    let wand = 'closed';
    let lastClose = -Infinity;
    return rec.readings.map((r, i) => {
        while (w < wandNotes.length && wandNotes[w].epoch <= r.epoch) {
            const t = wandNotes[w].text;
            wand = isClosedNote(t) ? 'closed' : t === 'wand open' ? 'open' : 'partly';
            if (wand === 'closed') lastClose = wandNotes[w].epoch;
            w++;
        }
        const prev = rec.readings[i - 1];
        const step = prev ? (r.epoch - prev.epoch) / 1000 : null;
        const tw = tSatFromGauge(Math.max(r.pr, 0));
        return {
            i,
            epoch: r.epoch,
            time: r.time,
            t: (r.epoch - r0) / 1000,
            dt: step !== null && step > 0 && step <= o.maxGap ? step : null, // null: gap before this sample
            m: r.m,
            u: Math.min(Math.max(r.hp / 100, 0), 1),
            hp: r.hp,
            pr: r.pr,
            raw: r.raw,
            tw,
            h: hfg(tw),
            pump: r.m === MODE_STEAM ? r.fl * (o.pumpScaleUsed ?? 1) : r.fl, // g/s
            pa: r.pa, // 1 while the steam process (the pump assist) runs
            tin,
            wand,
            sinceClose: (r.epoch - lastClose) / 1000,
        };
    });
}

const isIdle = (s, o) => s.m === MODE_STEAM && s.wand === 'closed' && s.sinceClose >= o.idleSettle && s.pr >= o.minPr;
const boiling = (s, o) => s.wand !== 'closed' || s.pr >= o.minPr;

// --- step 1: idle fit ---------------------------------------------------------------------------

export function idleWindows(samples, o) {
    const stretches = [];
    let cur = [];
    for (const s of samples) {
        const joins = cur.length && s.dt !== null && s.i === cur[cur.length - 1].i + 1;
        if (isIdle(s, o) && (joins || !cur.length)) cur.push(s);
        else {
            if (cur.length > 1) stretches.push(cur);
            cur = isIdle(s, o) ? [s] : [];
        }
    }
    if (cur.length > 1) stretches.push(cur);

    const windows = [];
    for (const st of stretches) {
        let start = 0;
        for (let j = 1; j < st.length; j++) {
            if (st[j].t - st[start].t >= o.window) {
                windows.push(st.slice(start, j + 1));
                start = j;
            }
        }
        if (st.length - start > 1 && st[st.length - 1].t - st[start].t >= o.window / 2) windows.push(st.slice(start));
    }
    return windows.map(ws => {
        let U = 0;
        let D = 0;
        let pumpJ = 0;
        for (let j = 1; j < ws.length; j++) {
            const dt = ws[j].dt;
            const twm = (ws[j].tw + ws[j - 1].tw) / 2;
            U += ((ws[j].u + ws[j - 1].u) / 2) * dt;
            D += (twm - o.room) * dt;
            pumpJ += ((ws[j].pump + ws[j - 1].pump) / 2) * CP_WATER * (twm - ws[j].tin) * dt;
        }
        return { t0: ws[0].time, T: ws[ws.length - 1].t - ws[0].t, U, D, pumpJ, delta: ws[ws.length - 1].tw - ws[0].tw };
    });
}

// Two steps. The loss comes from the steady windows (Tw changed by less than --steady K), where
// the heater only makes up the loss: that is what the estimate sees for most of a session, so a
// bias there would add up. The heat capacity then comes from all windows with that loss fixed.
// Fitting both at once lets the heat-up, where the metal runs ahead of the water, pull the loss
// off (in a simulated session it read 0.9 g of steam a minute with the wand closed).
export function fitIdle(windows, W, o = DEFAULTS) {
    if (windows.length < 2) return null;
    const ys = windows.map(w => w.U - w.pumpJ / W);
    const steady = windows.map((w, k) => ({ w, y: ys[k] })).filter(x => Math.abs(x.w.delta) < o.steady);
    const lossFrom = steady.length >= 2 ? steady : windows.map((w, k) => ({ w, y: ys[k] }));
    // Loss per kelvin: least squares through the origin, y = a * D.
    const a = lossFrom.reduce((s, x) => s + x.y * x.w.D, 0) / lossFrom.reduce((s, x) => s + x.w.D * x.w.D, 0);
    const sEE = windows.reduce((s, w) => s + w.delta * w.delta, 0);
    const maxDelta = Math.max(...windows.map(w => Math.abs(w.delta)));
    // Without a clear change of Tw in some window, C cannot be told apart from the noise.
    const cIdentified = maxDelta >= 3;
    const b = cIdentified ? windows.reduce((s, w, k) => s + w.delta * (ys[k] - a * w.D), 0) / sEE : 0;
    let ssRes = 0;
    let ssTot = 0;
    const yMean = ys.reduce((s, v) => s + v, 0) / ys.length;
    const residualW = [];
    windows.forEach((w, k) => {
        const r = ys[k] - a * w.D - b * w.delta;
        ssRes += r * r;
        ssTot += (ys[k] - yMean) ** 2;
        residualW.push((r * W) / w.T);
    });
    return {
        a,
        b,
        steadyN: steady.length,
        cIdentified,
        n: windows.length,
        r2: ssTot > 0 ? 1 - ssRes / ssTot : null,
        rmsW: Math.sqrt(residualW.reduce((s, v) => s + v * v, 0) / residualW.length),
        maxDelta,
    };
}

// --- step 2: jug runs ---------------------------------------------------------------------------

// Sums for steam_out = W*A - B over samples (from, to].
function runSums(samples, from, to, idle, o) {
    let A = 0;
    let B = 0;
    let pumped = 0;
    let gaps = 0;
    for (let j = from + 1; j <= to; j++) {
        const s = samples[j];
        const p = samples[j - 1];
        if (s.dt === null) {
            gaps++;
            continue;
        }
        const twm = (s.tw + p.tw) / 2;
        const hm = hfg(twm);
        const pumpm = (s.pump + p.pump) / 2;
        A += (((s.u + p.u) / 2 - idle.a * (twm - o.room)) * s.dt) / hm - (idle.b * (s.tw - p.tw)) / hm;
        B += (pumpm * CP_WATER * (twm - s.tin) * s.dt) / hm;
        pumped += pumpm * s.dt;
    }
    return { A, B, pumped, gaps };
}

export function runWindows(samples, notes, o) {
    const { runs } = findRuns(notes);
    const openNotes = notes.filter(n => isOpenNote(n.text));
    return runs.map(run => {
        const start = samples.findIndex(s => s.epoch >= run.open.epoch);
        let close = -1;
        for (let k = 0; k < samples.length && samples[k].epoch <= run.close.epoch; k++) close = k;
        if (start < 0 || close <= start) return { run, usable: false, why: 'no readings while the wand was open' };
        const before = samples.filter(s => s.epoch < run.open.epoch && s.epoch >= run.open.epoch - 5000 && s.m === MODE_STEAM);
        const twBefore = before.length ? median(before.map(s => s.tw)) : samples[start].tw;
        const nextOpen = openNotes.find(n => n.epoch > run.close.epoch);
        let end = close;
        let recoveredAt = null;
        let cut = null;
        for (let k = close + 1; k < samples.length; k++) {
            const s = samples[k];
            if (s.m !== MODE_STEAM) cut = `steam mode left at ${s.time}`;
            else if (s.dt === null) cut = `gap in the readings at ${s.time}`;
            else if (nextOpen && s.epoch >= nextOpen.epoch) cut = `next run at ${nextOpen.time}`;
            if (cut) break;
            end = k;
            if (recoveredAt === null && s.t >= samples[close].t + 5 && s.tw >= twBefore - o.recoverTol) recoveredAt = s.t;
            if (recoveredAt !== null && s.t >= recoveredAt + o.settle) break;
        }
        const complete = recoveredAt !== null && samples[end].t >= recoveredAt + o.settle - 1;
        return {
            run,
            usable: true,
            start,
            close,
            end,
            twBefore,
            recovered: recoveredAt !== null,
            complete,
            cut: complete ? null : (cut ?? 'end of the recording'),
            seconds: (run.close.epoch - run.open.epoch) / 1000,
            windowS: samples[end].t - samples[start].t,
        };
    });
}

// Relative least squares: the W that minimises the sum of squared relative errors.
function fitW(items) {
    let num = 0;
    let den = 0;
    for (const it of items) {
        num += (it.A * (it.G + it.B)) / (it.G * it.G);
        den += (it.A * it.A) / (it.G * it.G);
    }
    return den > 0 ? num / den : null;
}

// --- step 3: per-reading estimate and sessions -------------------------------------------------

// The count starts when the steam process starts (the boiler is within 5 °C of the steam target,
// Controller.cpp loopLogic) or when the wand first opens, whichever is first: during the heat-up
// before it nothing leaves, and the one-store budget would read the heat going into the metal
// ahead of the water as steam. A firmware estimator would start at the same point.
export function perSample(samples, idle, W, o) {
    const out = [];
    let deficit = 0;
    let counting = false;
    for (let i = 0; i < samples.length; i++) {
        const s = samples[i];
        if (s.m !== MODE_STEAM) {
            deficit = 0;
            counting = false;
            out.push({ steam: 0, deficit: 0 });
            continue;
        }
        counting ||= s.pa === 1 || s.wand !== 'closed';
        if (!counting) {
            out.push({ steam: 0, deficit: 0 });
            continue;
        }
        // dTw/dt from a centred difference over about 2 s each way, within the same stretch.
        let lo = i;
        let hi = i;
        while (lo > 0 && i - lo < 4 && samples[lo].dt !== null && samples[lo - 1].m === MODE_STEAM) lo--;
        while (hi < samples.length - 1 && hi - i < 4 && samples[hi + 1].dt !== null && samples[hi + 1].m === MODE_STEAM) hi++;
        const span = samples[hi].t - samples[lo].t;
        const dTw = span > 0 ? (samples[hi].tw - samples[lo].tw) / span : 0;
        let steam = 0;
        if (boiling(s, o))
            steam = (W * (s.u - idle.a * (s.tw - o.room)) - W * idle.b * dTw - s.pump * CP_WATER * (s.tw - s.tin)) / s.h;
        if (s.dt !== null && i > 0 && samples[i - 1].m === MODE_STEAM) deficit += ((steam + out[i - 1].steam) / 2 - (s.pump + samples[i - 1].pump) / 2) * s.dt;
        out.push({ steam, deficit });
    }
    return out;
}

// The refill after steam is a pulse of steamFillTime seconds (1 s on the owner's machine), which
// readings every 0.5 s catch as 2 or 3 samples: summed, it reads anywhere from 6 to 10 g for 8 g.
// With the setting known, the refill is the pump model's flow during the pulse times its length.
export function sessions(samples, est, fillTimeS = null) {
    const list = [];
    for (let i = 0; i < samples.length; i++) {
        if (samples[i].m !== MODE_STEAM || (i > 0 && samples[i - 1].m === MODE_STEAM)) continue;
        let j = i;
        while (j + 1 < samples.length && samples[j + 1].m === MODE_STEAM) j++;
        let steam = 0;
        let pump = 0;
        for (let k = i + 1; k <= j; k++) {
            if (samples[k].dt === null) continue;
            steam += ((est[k].steam + est[k - 1].steam) / 2) * samples[k].dt;
            pump += ((samples[k].pump + samples[k - 1].pump) / 2) * samples[k].dt;
        }
        let refill = 0;
        const flows = [];
        const left = j + 1 < samples.length;
        for (let k = j + 1; k < samples.length && samples[k].t - samples[j + 1].t <= 15; k++) {
            if (samples[k].pump > 0) flows.push(samples[k].pump);
            if (k > j + 1 && samples[k].dt !== null) refill += ((samples[k].pump + samples[k - 1].pump) / 2) * samples[k].dt;
        }
        const fromSetting = fillTimeS !== null && flows.length > 0;
        if (fromSetting) refill = median(flows) * fillTimeS;
        list.push({
            from: samples[i].time,
            to: samples[j].time,
            minutes: (samples[j].t - samples[i].t) / 60,
            steam,
            pump,
            missing: est[j].deficit,
            left,
            leftTo: left ? (MODES[samples[j + 1].m] ?? samples[j + 1].m) : null,
            refill,
            refillFrom: fromSetting ? `${f(median(flows), 1)} ml/s for the ${fillTimeS} s steamFillTime` : 'readings summed; a 1 s refill reads 25 % either way',
        });
        i = j;
    }
    return list;
}

// --- the whole analysis -------------------------------------------------------------------------

export function analyse(rec, opts = {}) {
    const o = { ...DEFAULTS, ...opts };
    const pumpChecks = findPumpChecks(rec.readings, rec.notes).filter(c => c.found && c.scale !== null);
    const [lo, hi] = o.pumpScaleRange;
    const usable = pumpChecks.filter(c => c.scale >= lo && c.scale <= hi);
    if (o.pumpScale !== null) {
        o.pumpScaleUsed = o.pumpScale;
        o.pumpScaleFrom = 'given with --pump-scale';
    } else if (usable.length) {
        o.pumpScaleUsed = median(usable.map(c => c.scale));
        o.pumpScaleFrom = `from the pump check at ${usable.map(c => c.from).join(', ')}`;
    } else {
        o.pumpScaleUsed = 1;
        o.pumpScaleFrom = pumpChecks.length
            ? `pump check at ${pumpChecks[0].from} gave ${f(pumpChecks[0].scale * 100, 0)} %, outside ${lo * 100} to ${hi * 100} %: not used; model taken as right`
            : 'no pump check: model taken as right (R3)';
    }
    const samples = prepare(rec, o);
    const windows = idleWindows(samples, o);
    const runWins = runWindows(samples, rec.notes, o);

    let W = o.watts;
    let fitted = false;
    let idle = fitIdle(windows, W, o);
    let items = [];
    const computeItems = () =>
        runWins
            .filter(rw => rw.usable)
            .map(rw => ({
                rw,
                G: rw.run.grams,
                ...runSums(samples, rw.start, rw.end, idle, o),
                live: runSums(samples, rw.start, rw.close, idle, o),
            }));
    for (let iter = 0; idle && iter < 20; iter++) {
        items = computeItems();
        const weighed = items.filter(it => !it.rw.run.partly && it.G > 0 && it.rw.recovered);
        const Wn = weighed.length ? fitW(weighed) : null;
        if (!Wn || Wn <= 0) break;
        fitted = true;
        const done = Math.abs(Wn - W) < 0.1;
        W = Wn;
        idle = fitIdle(windows, W, o);
        if (done) break;
    }
    if (idle) items = computeItems();

    const weighed = items.filter(it => !it.rw.run.partly && it.G > 0 && it.rw.recovered);
    for (const it of items) {
        it.est = W * it.A - it.B;
        it.estLive = W * it.live.A - it.live.B;
        it.estWatts = o.watts * it.A - it.B;
        const others = weighed.filter(x => x !== it);
        it.Wloo = others.length ? fitW(others) : null;
        it.estLoo = it.Wloo ? it.Wloo * it.A - it.B : null;
        it.Wself = it.A > 0 && it.G > 0 ? (it.G + it.B) / it.A : null;
        it.err = it.G ? (it.est - it.G) / it.G : null;
        it.errLoo = it.G && it.estLoo !== null ? (it.estLoo - it.G) / it.G : null;
        it.errWatts = it.G ? (it.estWatts - it.G) / it.G : null;
    }

    const est = idle ? perSample(samples, idle, W, o) : samples.map(() => ({ steam: 0, deficit: 0 }));
    const fillTime = Number(rec.settings?.steamFillTime);
    const sess = idle ? sessions(samples, est, Number.isFinite(fillTime) && fillTime > 0 ? fillTime : null) : [];

    // The quest's 3.4 gap, wand closed, by heater duty.
    const bins = [
        [0, 10],
        [10, 25],
        [25, 50],
        [50, 75],
        [75, 101],
    ];
    const gap = bins.map(([lo, hi]) => {
        const xs = samples.filter(s => isIdle(s, o) && s.hp >= lo && s.hp < hi).map(s => s.raw - s.tw);
        return { lo, hi: Math.min(hi, 100), n: xs.length, median: median(xs) };
    });

    const looOk = weighed.length >= 3 && weighed.every(it => it.errLoo !== null && Math.abs(it.errLoo) <= o.tolerance);
    return { o, samples, windows, idle, W, fitted, items, weighed, est, sessions: sess, gap, pass: looOk };
}

// --- report -------------------------------------------------------------------------------------

const pct = v => (v === null || v === undefined ? '-' : `${v >= 0 ? '+' : ''}${(v * 100).toFixed(0)}%`);

export function report(path, rec, res) {
    const { o, idle, W } = res;
    const lines = [];
    const out = s => lines.push(s);
    out(path);
    out(`  room ${o.room} °C, tank water ${o.tankWater ?? o.room} °C, starting heater value ${o.watts} W`);
    out(`  pump in steam mode: model x ${f(o.pumpScaleUsed, 2)}, ${o.pumpScaleFrom}`);

    out('\n1. Idle fit (wand closed, steam mode, no steam leaving)');
    if (!idle) {
        out(`  not enough idle readings: ${res.windows.length} window(s) of ${o.window} s; need 2 or more`);
        out('  Nothing else can be fitted.');
        return lines.join('\n');
    }
    const twIdle = median(res.samples.filter(s => isIdle(s, o)).map(s => s.tw));
    out(
        `  ${idle.n} windows of about ${o.window} s, ${idle.steadyN} of them steady (Tw changed by less than ${o.steady} K); ` +
            `R² ${f(idle.r2, 3)}; residual ${f(idle.rmsW, 0)} W rms` +
            (idle.steadyN < 2 ? '\n  too few steady windows: loss and heat capacity fitted together' : ''),
    );
    out(`  heat lost to the room: ${f(W * idle.a, 2)} W/K, ${f(W * idle.a * (twIdle - o.room), 0)} W with the water at ${f(twIdle)} °C (its median, idle)`);
    out(
        idle.cIdentified
            ? `  heat capacity of water and metal: ${f(W * idle.b, 0)} J/K (largest change of Tw in one window: ${f(idle.maxDelta)} K)`
            : '  heat capacity: not identified, Tw hardly changed in the idle windows; taken as 0',
    );
    out(`  idle heater duty this implies: ${f(idle.a * (twIdle - o.room) * 100)}%`);

    out('\n2. Jug runs');
    out(
        res.fitted
            ? `  heater at full duty, fitted to the fully open runs: W = ${f(W, 0)} W (starting value ${o.watts} W)`
            : `  W not fitted (no complete fully open run with a weight); using ${o.watts} W`,
    );
    if (res.fitted && (W < 800 || W > 2000))
        out('  W is outside 800 to 2000 W, which no home espresso heater is: check the wand notes, the weights and the idle run');
    out('  open at    s      jug   to close  to recovery (window)        W left out -> estimate   with W only from this run');
    for (const it of res.items) {
        const rw = it.rw;
        const tag = rw.run.partly ? ' partly' : '';
        const window = `${f(rw.windowS, 0)} s${rw.complete ? '' : '*'}`;
        out(
            `  ${rw.run.open.time}  ${f(rw.seconds, 0).padStart(3)}${tag.padEnd(7)} ${(it.G === null ? '-' : `${it.G} g`).padStart(5)}` +
                `   ${f(it.estLive).padStart(6)} g   ${f(it.est).padStart(6)} g ${pct(it.err).padStart(5)} (${window.padStart(6)})` +
                `   ${it.Wloo ? `${f(it.Wloo, 0)} W -> ${f(it.estLoo)} g ${pct(it.errLoo)}` : '-'.padEnd(20)}   ${it.Wself ? `${f(it.Wself, 0)} W` : '-'}`,
        );
        if (!rw.complete)
            out(`      * window cut short: ${rw.cut}${rw.recovered ? ` (recovered, but less than ${o.settle} s after)` : '; the boiler had not recovered, so this run is not used'}`);
        if (it.gaps) out(`      ${it.gaps} gap(s) in the readings inside the window`);
    }
    if (!res.items.length) out('  none: the recording has no wand notes');
    out(`  with ${o.watts} W instead of the fit: ${res.items.filter(it => it.G).map(it => `${it.rw.run.open.time} ${pct(it.errWatts)}`).join(', ') || '-'}`);

    out('\n3. Water per steam session (estimate; pump from the pump model)');
    for (const s of res.sessions) {
        out(
            `  ${s.from} to ${s.to} (${f(s.minutes)} min): steam out ${f(s.steam, 0)} g, pump in ${f(s.pump, 0)} g, ` +
                `missing at the end ${f(s.missing, 0)} g` +
                (s.left ? `; refill after it (${s.leftTo}) ${f(s.refill, 1)} g (${s.refillFrom}), still missing ${f(s.missing - s.refill, 0)} g` : ''),
        );
    }
    if (!res.sessions.length) out('  no steam mode in this recording');

    out('\n   Gap (raw thermocouple minus Tw) with the wand closed, by heater duty (quest 3.4)');
    for (const g of res.gap) out(`   ${String(g.lo).padStart(3)}-${String(g.hi).padEnd(3)}%  ${String(g.n).padStart(5)} readings  ${g.median === null ? '-' : `${f(g.median)} K`}`);

    out('\nStage 1 done-when');
    out(
        `  ${res.pass ? 'PASS' : 'NOT YET'}  every fully open run within ${o.tolerance * 100} % of its weight, ` +
            `with W fitted to the other runs: ${res.weighed.length} run(s), ` +
            `worst ${pct(res.weighed.reduce((m, it) => (it.errLoo !== null && Math.abs(it.errLoo) > Math.abs(m ?? 0) ? it.errLoo : m), null))}` +
            (res.weighed.length < 3 ? '; needs 3 fully open runs with a weight, each followed by a recovery' : ''),
    );
    return lines.join('\n');
}

function writeCsv(path, rec, res) {
    const outPath = path.replace(/\.csv$/i, '') + '.fit.csv';
    const cols = ['t_s', 'local_time', 'm', 'wand', 'hp', 'raw', 'pr', 'tw', 'gap', 'pump_gps', 'steam_gps', 'deficit_g'];
    const rows = res.samples.map((s, i) =>
        [
            s.t.toFixed(2),
            s.time,
            s.m,
            s.wand,
            f(s.hp, 1),
            f(s.raw, 2),
            f(s.pr, 3),
            f(s.tw, 2),
            f(s.raw - s.tw, 2),
            f(s.pump, 3),
            f(res.est[i].steam, 3),
            f(res.est[i].deficit, 2),
        ].join(','),
    );
    writeFileSync(outPath, [cols.join(','), ...rows].join('\n') + '\n');
    return outPath;
}

function main() {
    const argv = process.argv.slice(2);
    const opts = {};
    let path = null;
    let csv = false;
    const numeric = { '--watts': 'watts', '--room': 'room', '--tank': 'tankWater', '--window': 'window', '--settle': 'settle', '--min-pr': 'minPr', '--pump-scale': 'pumpScale' };
    for (let i = 0; i < argv.length; i++) {
        if (argv[i] in numeric) {
            const v = Number(argv[++i]);
            if (!Number.isFinite(v)) usage(`${argv[i - 1]} needs a number`);
            opts[numeric[argv[i - 1]]] = v;
        } else if (argv[i] === '--csv') csv = true;
        else if (argv[i].startsWith('--')) usage(`unknown option ${argv[i]}`);
        else if (!path) path = argv[i];
        else usage(`unexpected argument ${argv[i]}`);
    }
    if (!path) usage('no recording given');
    let rec;
    try {
        rec = loadRecording(path);
    } catch (e) {
        console.error(e.message);
        process.exit(1);
    }
    if (!rec.readings.length) {
        console.error('no readings in this file');
        process.exit(1);
    }
    const res = analyse(rec, opts);
    console.log(report(path, rec, res));
    if (csv) console.log(`\nper-reading estimate -> ${writeCsv(path, rec, res)}`);
}

function usage(problem) {
    console.error(
        `${problem}\nusage: node fit_budget.mjs <recording.csv> [--watts W] [--room °C] [--tank °C] [--window s] [--settle s] [--min-pr bar] [--pump-scale k] [--csv]`,
    );
    process.exit(2);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) main();
