/* GX-01 · pitch detection (YIN on a 2× decimated buffer). GX.pitch(buf, sampleRate) → { f, note, name, cents } | null */
(() => {
'use strict';
const NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
let x = new Float32Array(0), d = new Float32Array(0);

GX.pitch = (buf, sr) => {
  const n = buf.length >> 1, fs = sr / 2;
  if (x.length !== n) { x = new Float32Array(n); d = new Float32Array(n); }
  let e = 0;
  for (let i = 0; i < n; i++) { const v = (buf[2 * i] + buf[2 * i + 1]) * .5; x[i] = v; e += v * v; }
  if (Math.sqrt(e / n) < .004) return null;                       // too quiet to judge

  const W = n >> 1, tMin = Math.max(2, Math.floor(fs / 1400)), tMax = Math.min(W - 2, Math.ceil(fs / 55));
  d[0] = 1;
  let run = 0;
  for (let t = 1; t <= tMax; t++) {
    let s = 0;
    for (let j = 0; j < W; j++) { const v = x[j] - x[j + t]; s += v * v; }
    run += s;
    d[t] = run > 0 ? s * t / run : 1;                               // cumulative mean normalised difference
  }
  let tau = -1;
  for (let t = tMin; t <= tMax; t++) {
    if (d[t] < .12) { while (t + 1 <= tMax && d[t + 1] < d[t]) t++; tau = t; break; }
  }
  if (tau < 0) {
    let best = tMin;
    for (let t = tMin; t <= tMax; t++) if (d[t] < d[best]) best = t;
    if (d[best] > .25) return null;
    tau = best;
  }
  const a = d[tau - 1], b = d[tau], c = d[tau + 1] !== undefined ? d[tau + 1] : b, den = a - 2 * b + c;
  const t = tau + (den ? .5 * (a - c) / den : 0);
  const f = fs / t;
  const m = 69 + 12 * Math.log2(f / 440), note = Math.round(m);
  return { f, note, cents: (m - note) * 100, name: NAMES[((note % 12) + 12) % 12] + (Math.floor(note / 12) - 1) };
};
})();
