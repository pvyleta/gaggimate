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
