// Saturation temperature of water from pressure, for SQ-01.
//
// Values: IAPWS-IF97 saturation temperatures, absolute pressure in bar. The pressure sensor on
// the Gaggiuino PCB reads gauge pressure, so add the room's atmospheric pressure first.

export const ATMOSPHERE_BAR = 1.013;

// [absolute bar, °C]
const T_SAT = [
    [1.0, 99.61],
    [1.5, 111.35],
    [2.0, 120.21],
    [2.5, 127.41],
    [3.0, 133.52],
    [3.5, 138.86],
    [4.0, 143.61],
    [4.5, 147.9],
    [5.0, 151.83],
    [5.5, 155.46],
    [6.0, 158.83],
    [7.0, 164.95],
    [8.0, 170.41],
    [9.0, 175.36],
    [10.0, 179.88],
    [12.0, 187.96],
    [13.0, 191.6],
];

// Water temperature under its own steam at this gauge pressure, °C. Linear between table
// points (error under 0.3 °C); below 0 bar gauge it returns the boiling point at 1 atm.
export function tSatFromGauge(gaugeBar, atmosphereBar = ATMOSPHERE_BAR) {
    const p = Math.max(gaugeBar + atmosphereBar, T_SAT[0][0]);
    for (let i = 1; i < T_SAT.length; i++) {
        const [p1, t1] = T_SAT[i];
        if (p <= p1) {
            const [p0, t0] = T_SAT[i - 1];
            return t0 + ((t1 - t0) * (p - p0)) / (p1 - p0);
        }
    }
    return T_SAT[T_SAT.length - 1][1];
}

// Gauge pressure at which water boils at t °C: the inverse of tSatFromGauge, by bisection.
// Below 100 °C it returns a negative gauge pressure; callers clamp it.
export function gaugeFromTSat(t, atmosphereBar = ATMOSPHERE_BAR) {
    let lo = T_SAT[0][0] - atmosphereBar;
    let hi = T_SAT[T_SAT.length - 1][0] - atmosphereBar;
    if (t <= T_SAT[0][1]) return lo;
    for (let i = 0; i < 60; i++) {
        const mid = (lo + hi) / 2;
        if (tSatFromGauge(mid, atmosphereBar) < t) lo = mid;
        else hi = mid;
    }
    return (lo + hi) / 2;
}

// [°C, J/g]: heat to turn 1 g of boiling water at that temperature into steam (IAPWS-IF97).
const H_FG = [
    [100, 2256.4],
    [110, 2229.6],
    [120, 2202.1],
    [130, 2173.7],
    [140, 2144.3],
    [150, 2113.7],
    [160, 2082.0],
    [170, 2048.8],
    [180, 2014.2],
    [190, 1977.9],
];

export function hfg(t) {
    if (t <= H_FG[0][0]) return H_FG[0][1];
    for (let i = 1; i < H_FG.length; i++) {
        const [t1, h1] = H_FG[i];
        if (t <= t1) {
            const [t0, h0] = H_FG[i - 1];
            return h0 + ((h1 - h0) * (t - t0)) / (t1 - t0);
        }
    }
    return H_FG[H_FG.length - 1][1];
}

// Specific heat of liquid water, J/(g K), close enough from 20 °C to 160 °C (4.18 to 4.34).
export const CP_WATER = 4.2;
