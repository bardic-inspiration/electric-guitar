/* 02 COMP · feed-forward compressor, soft knee, parallel mix, zero latency (AudioWorklet).
   (DynamicsCompressorNode is avoided on purpose: it adds ~6 ms of look-ahead delay.) */
(() => {
'use strict';
const { todb } = GX.util;
const KNEE = 6;
const curve = (x, T, R) => {
  const o = x - T;
  if (2 * o < -KNEE) return x;
  if (2 * Math.abs(o) <= KNEE) return x + (1 / R - 1) * (o + KNEE / 2) * (o + KNEE / 2) / (2 * KNEE);
  return T + o / R;
};
let grMax = 0;

GX.module({
  id: 'comp', name: 'Comp', tag: 'CP', order: 20,
  params: {
    thresh:  { l: 'Thresh',  min: -50, max: 0, def: -24, unit: 'dB', step: .5 },
    ratio:   { l: 'Ratio',   min: 1, max: 20, def: 4, unit: ':1', scale: 'log' },
    attack:  { l: 'Attack',  min: .1, max: 100, def: 8, unit: 'ms', scale: 'log' },
    release: { l: 'Release', min: 10, max: 1000, def: 150, unit: 'ms', scale: 'log' },
    level:   { l: 'Level',   min: -6, max: 24, def: 6, unit: 'dB', step: .5 },
    mix:     { l: 'Mix',     min: 0, max: 1, def: 1, unit: '%' },
  },
  presets: [
    { name: 'Gentle',     v: { thresh: -20, ratio: 2, attack: 15, release: 180, level: 3, mix: 1 } },
    { name: 'Squash',     v: { thresh: -32, ratio: 8, attack: 1.5, release: 90, level: 12, mix: 1 } },
    { name: 'Sustain',    v: { thresh: -38, ratio: 10, attack: 4, release: 450, level: 15, mix: 1 } },
    { name: 'Parallel',   v: { thresh: -42, ratio: 12, attack: 1, release: 120, level: 16, mix: .5 } },
    { name: 'Funk Snap',  v: { thresh: -26, ratio: 5, attack: 25, release: 70, level: 7, mix: 1 } },
    { name: 'Limiter',    v: { thresh: -8, ratio: 20, attack: .2, release: 60, level: 4, mix: 1 } },
  ],
  worklet: function () {
    class Comp extends AudioWorkletProcessor {
      static get parameterDescriptors() {
        const k = (name, def, min, max) => ({ name, defaultValue: def, minValue: min, maxValue: max, automationRate: 'k-rate' });
        return [k('thresh', -24, -96, 0), k('ratio', 4, 1, 100), k('attack', 8, .01, 1000), k('release', 150, 1, 5000), k('level', 6, -48, 48), k('mix', 1, 0, 1)];
      }
      constructor() { super(); this.y = 0; this.n = 0; this.max = 0; this.inPk = 0; }
      process([inp], [out], P) {
        if (!inp.length) { for (const o of out) o.fill(0); return true; }
        const fs = sampleRate, N = out[0].length, C = out.length, W = 6;
        const T = P.thresh[0], R = P.ratio[0], mix = P.mix[0], mk = P.level[0];
        const aA = Math.exp(-1 / (fs * P.attack[0] / 1000)), aR = Math.exp(-1 / (fs * P.release[0] / 1000));
        let y = this.y, max = this.max, pk = this.inPk;
        for (let i = 0; i < N; i++) {
          let a = 0;
          for (let c = 0; c < inp.length; c++) { const v = inp[c][i]; const m = v < 0 ? -v : v; if (m > a) a = m; }
          if (a > pk) pk = a;
          const xg = a > 1e-6 ? 20 * Math.log10(a) : -120, o = xg - T;
          let yg;
          if (2 * o < -W) yg = xg;
          else if (2 * Math.abs(o) <= W) yg = xg + (1 / R - 1) * (o + W / 2) * (o + W / 2) / (2 * W);
          else yg = T + o / R;
          const xl = xg - yg;
          y = xl > y ? aA * y + (1 - aA) * xl : aR * y + (1 - aR) * xl;
          if (y > max) max = y;
          const g = Math.pow(10, (mk - y) / 20), k = mix * g + (1 - mix);
          for (let c = 0; c < C; c++) out[c][i] = (inp[c] || inp[0])[i] * k;
        }
        this.y = y;
        if ((++this.n & 7) === 0) { this.port.postMessage([max, pk]); max = 0; pk = 0; }
        this.max = max; this.inPk = pk;
        return true;
      }
    }
    registerProcessor('gx-comp', Comp);
  },
  create(a) {
    const n = a.worklet('gx-comp');
    const inst = { input: n, output: n, gr: 0, inPk: 0 };
    n.port.onmessage = e => { [inst.gr, inst.inPk] = e.data; };
    inst.set = v => { for (const k of ['thresh', 'ratio', 'attack', 'release', 'level', 'mix']) a.glide(n.parameters.get(k), v[k], .01); };
    return inst;
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      // transfer curve, input −60..0 dB across the width, output shown without make-up gain
      const C = rt.C, d = rt.d, v = rt.v, lo = -60;
      const X = x => (x - lo) / -lo * W, Y = y => H - d - Math.max(0, Math.min(1, (y - lo) / -lo)) * (H - 3 * d);
      g.clearRect(0, 0, W, H);
      g.fillStyle = C.line2;
      for (let x = 0; x < W; x += 4 * d) { const t = lo + x / W * -lo; g.fillRect(x, Math.round(Y(t)), 2 * d, d); }
      g.beginPath();
      for (let i = 0; i <= 60; i++) { const x = lo + i; i ? g.lineTo(X(x), Y(curve(x, v.thresh, v.ratio))) : g.moveTo(X(x), Y(curve(x, v.thresh, v.ratio))); }
      g.strokeStyle = C.ink; g.lineWidth = 1.25 * d; g.stroke();
      g.fillStyle = C.accent; g.fillRect(Math.round(X(v.thresh)) - d / 2, H - 4 * d, d, 3 * d);
      if (rt.live && rt.on) {
        grMax = Math.max(rt.inst.gr, grMax * .9);
        const xi = Math.max(lo, todb(rt.inst.inPk));
        if (xi > lo) { g.fillStyle = C.accent; g.beginPath(); g.arc(X(xi), Y(curve(xi, v.thresh, v.ratio)), 2.5 * d, 0, 7); g.fill(); }
        // gain-reduction bar, top-right, grows leftward (0..24 dB)
        const w = Math.min(1, grMax / 24) * W * .35;
        g.fillStyle = C.accent; g.fillRect(W - w, 0, w, 3 * d);
      } else grMax = 0;
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
