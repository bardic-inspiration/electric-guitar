/* 04 DRIVE · four clipping circuits (overdrive, crunch, distortion, fuzz), pre-emphasis, tone filter
   and automatic level compensation.
   Low-latency clipper (AudioWorklet): 2× oversampling through polyphase IIR half-band filters plus
   first-order antiderivative anti-aliasing (ADAA). ~3 samples of delay, versus 192 samples (4 ms)
   for a WaveShaperNode with oversample = '4x'. */
(() => {
'use strict';
const { db, clamp } = GX.util;
const H = 8, N = 4096, R = .25;   // clipper table spans v ∈ [−H, H]; R ≈ typical guitar peak after the input stage

const MODES = [
  // OD: mid-focused soft clip summed with the clean signal (screamer-style), gentle tone
  { curve: v => Math.tanh(v), gain: [0, 40], hp: 720, peq: [1000, 0, .7], dry: 1, scoop: 0, tone: [700, 6000], att: .3, trim: 1 },
  // CRUNCH: asymmetric tube-like saturation with a bright pre-emphasis
  { curve: v => Math.tanh(v + .4) - Math.tanh(.4), gain: [4, 40], hp: 110, peq: [2600, 5, .7], dry: 0, scoop: 0, tone: [1800, 9000], att: .9, trim: 1 },
  // DIST: hard knee clip, upper-mid focus
  { curve: v => v / Math.pow(1 + Math.pow(Math.abs(v), 2.5), .4), gain: [14, 50], hp: 90, peq: [1400, 4, .8], dry: 0, scoop: 0, tone: [900, 7500], att: .9, trim: .75 },
  // FUZZ: heavy asymmetric saturation, scooped mids
  { curve: v => Math.tanh(2 * v + .3) - Math.tanh(.3), gain: [20, 56], hp: 60, peq: [600, 3, .6], dry: 0, scoop: -9, tone: [1500, 9000], att: 1, trim: .8 },
];
// per mode: normalised curve f, its table, and the table of its exact integral F (for ADAA)
for (const m of MODES) {
  let pk = 0;
  for (let i = 0; i <= 64; i++) pk = Math.max(pk, Math.abs(m.curve(-H + 2 * H * i / 64)));
  m.f = v => m.curve(clamp(v, -H, H)) / pk;
  const f = m.tf = new Float32Array(N), F = m.tF = new Float64Array(N), step = 2 * H / (N - 1);
  for (let i = 0; i < N; i++) f[i] = m.f(-H + i * step);
  for (let i = 1; i < N; i++) F[i] = F[i - 1] + step * (f[i - 1] + f[i]) / 2;
}
const gainOf = (m, v) => db(m.gain[0] + v.gain * (m.gain[1] - m.gain[0]));
const toneOf = (m, v) => m.tone[0] * Math.pow(m.tone[1] / m.tone[0], v.tone);
// Level compensation: match the energy of a simulated plucked note (decaying 196 Hz sine at level R)
// before and after the clipper, so turning up gain adds saturation rather than volume.
const SIM = Float32Array.from({ length: 4800 }, (_, i) => R * Math.exp(-i / 4800 / .6) * Math.sin(2 * Math.PI * 196 * i / 4800));
const makeup = (m, g) => {
  let si = 0, so = 0;
  for (const x of SIM) { const y = m.dry * x + m.f(g * m.att * x); si += x * x; so += y * y; }
  return m.trim * Math.sqrt(si / so);
};

/* Elliptic polyphase half-band coefficients (after Laurent de Soras' HIIR designer).
   6 coefficients, transition band 0.1: flat to ~19 kHz at 48 kHz, >100 dB alias rejection. */
function halfband(nc, tbw) {
  let k = Math.tan((1 - tbw * 2) * Math.PI / 4); k *= k;
  const kk = Math.pow(1 - k * k, .25), e = .5 * (1 - kk) / (1 + kk), e4 = e ** 4;
  const q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4))), order = nc * 2 + 1, c = [];
  for (let n = 1; n <= nc; n++) {
    let num = 0, den = 0, i = 0, j = 1, t;
    do { t = Math.pow(q, i * (i + 1)) * Math.sin((i * 2 + 1) * n * Math.PI / order) * j; num += t; j = -j; i++; } while (Math.abs(t) > 1e-100);
    i = 1; j = -1;
    do { t = Math.pow(q, i * i) * Math.cos(i * 2 * n * Math.PI / order) * j; den += t; j = -j; i++; } while (Math.abs(t) > 1e-100);
    const w = num * Math.pow(q, .25) / (den + .5), w2 = w * w, x = Math.sqrt((1 - w2 * k) * (1 - w2 / k)) / (1 + w2);
    c.push((1 - x) / (1 + x));
  }
  return c;
}
const COEFS = halfband(6, .1);

GX.module({
  id: 'drive', name: 'Drive', tag: 'DR', order: 40,
  params: {
    mode:  { l: 'Mode',  opts: ['OD', 'CRUNCH', 'DIST', 'FUZZ'], def: 0 },
    gain:  { l: 'Gain',  min: 0, max: 1, def: .5, unit: '%' },
    tone:  { l: 'Tone',  min: 0, max: 1, def: .5, unit: '%' },
    level: { l: 'Level', min: -18, max: 12, def: 0, unit: 'dB', step: .5 },
  },
  presets: [
    { name: 'Clean Boost',     v: { mode: 0, gain: 0, tone: .6, level: 6 } },
    { name: 'Edge of Breakup', v: { mode: 1, gain: .2, tone: .55, level: 0 } },
    { name: 'Blues Drive',     v: { mode: 0, gain: .45, tone: .45, level: 0 } },
    { name: 'Crunch',          v: { mode: 1, gain: .5, tone: .5, level: 0 } },
    { name: 'Classic Rock',    v: { mode: 2, gain: .45, tone: .5, level: 0 } },
    { name: 'High Gain',       v: { mode: 2, gain: .85, tone: .45, level: -1 } },
    { name: 'Fuzz',            v: { mode: 3, gain: .55, tone: .55, level: 0 } },
    { name: 'Doom Fuzz',       v: { mode: 3, gain: .95, tone: .3, level: 0 } },
  ],
  worklet: function () {
    // input 0: pre-gained clip path (v-domain), input 1: clean path. Output: clean·dry + clip(v), mono.
    class Clip extends AudioWorkletProcessor {
      static get parameterDescriptors() { return [{ name: 'dry', defaultValue: 0, minValue: 0, maxValue: 4, automationRate: 'k-rate' }]; }
      constructor(o) {
        super();
        const p = o.processorOptions;
        this.c = Float64Array.from(p.coefs);
        const n = this.c.length + 2;
        this.mu = new Float64Array(n); this.md = new Float64Array(n); this.mo = new Float64Array(n);
        this.pv = 0; this.pd = 0; this.s0 = 0; this.s1 = 0;
        this.load(p);
        this.port.onmessage = e => this.load(e.data);
      }
      load(t) { this.f = t.f; this.F = t.F; this.H = t.H; this.N = t.f.length; this.step = 2 * t.H / (this.N - 1); this.inv = 1 / this.step; }
      // two-path all-pass cascade (one polyphase step); result in this.s0 / this.s1
      ap(m, a, b) {
        const c = this.c, n = c.length;
        for (let i = 2; i < n + 2; i += 2) {
          const t0 = (a - m[i]) * c[i - 2] + m[i - 2], t1 = (b - m[i + 1]) * c[i - 1] + m[i - 1];
          m[i - 2] = a; m[i - 1] = b; a = t0; b = t1;
        }
        m[n] = a; m[n + 1] = b; this.s0 = a; this.s1 = b;
      }
      fv(v) {
        const H = this.H, f = this.f;
        if (v >= H) return f[this.N - 1];
        if (v <= -H) return f[0];
        const p = (v + H) * this.inv, i = p | 0, t = p - i;
        return f[i] + (f[i + 1] - f[i]) * t;
      }
      Fv(v) {
        const H = this.H, f = this.f, F = this.F, N = this.N;
        if (v >= H) return F[N - 1] + f[N - 1] * (v - H);
        if (v <= -H) return f[0] * (v + H);
        const p = (v + H) * this.inv, i = p | 0, t = p - i;
        return F[i] + this.step * t * (f[i] + .5 * (f[i + 1] - f[i]) * t);
      }
      adaa(v) {
        const d = v - this.pv;
        const y = Math.abs(d) < 1e-5 ? this.fv(.5 * (v + this.pv)) : (this.Fv(v) - this.Fv(this.pv)) / d;
        this.pv = v;
        return y;
      }
      process(inputs, [out], P) {
        const o = out[0], x = inputs[0][0], dr = inputs[1] && inputs[1][0], g = P.dry[0];
        for (let i = 0; i < o.length; i++) {
          const xi = x ? x[i] : 0, di = dr ? dr[i] : 0;
          this.ap(this.mu, xi, xi); const u0 = this.s0, u1 = this.s1;   // upsample clip path
          this.ap(this.md, di, di); const e0 = this.s0, e1 = this.s1;   // upsample clean path
          // clip at 2×; clean path gets the same half-sample average ADAA applies in its linear region
          const y0 = this.adaa(u0) + g * .5 * (e0 + this.pd);
          const y1 = this.adaa(u1) + g * .5 * (e1 + e0);
          this.pd = e1;
          this.ap(this.mo, y1, y0);                                       // downsample
          o[i] = .5 * (this.s0 + this.s1);
        }
        return true;
      }
    }
    registerProcessor('gx-clip', Clip);
  },
  create(a) {
    const input = a.gain(1), output = a.gain(1);
    const tables = m => ({ f: m.tf, F: m.tF, H });
    const clip = a.worklet('gx-clip', {
      numberOfInputs: 2, numberOfOutputs: 1, outputChannelCount: [1], channelCount: 1, channelCountMode: 'explicit',
      processorOptions: Object.assign({ coefs: COEFS }, tables(MODES[0])),
    });
    const hp = a.bq('highpass', 720, -3), peq = a.bq('peaking', 1000, .7, 0), pre = a.gain(1);
    const scoop = a.bq('peaking', 1000, .5, 0), lp = a.bq('lowpass', 4000, -3), dc = a.bq('highpass', 20, -3), lvl = a.gain(1);
    input.connect(hp).connect(peq).connect(pre).connect(clip, 0, 0);
    input.connect(clip, 0, 1);
    clip.connect(scoop).connect(lp).connect(dc).connect(lvl).connect(output);
    let mode = 0;
    return {
      input, output,
      latency: 3 / a.ctx.sampleRate,
      set(v) {
        const m = MODES[v.mode], g = gainOf(m, v);
        if (v.mode !== mode) { clip.port.postMessage(tables(m)); mode = v.mode; }
        a.glide(hp.frequency, m.hp, .01);
        a.glide(peq.frequency, m.peq[0], .01); a.glide(peq.gain, m.peq[1], .01); a.glide(peq.Q, m.peq[2], .01);
        a.glide(scoop.gain, m.scoop, .01);
        a.glide(clip.parameters.get('dry'), m.dry, .01);
        a.glide(pre.gain, g, .01);
        a.glide(lp.frequency, toneOf(m, v), .01);
        a.glide(lvl.gain, makeup(m, g) * db(v.level), .01);
      },
    };
  },
  vis: {
    draw(g, W, H2, rt) {
      // clipping transfer curve of the current mode/gain (input −1..1 → output, normalised)
      const C = rt.C, d = rt.d, m = MODES[rt.v.mode], k = gainOf(m, rt.v) * R * m.att, n = Math.abs(m.f(k)) || 1;
      const mid = H2 / 2, X = x => (x + 1) / 2 * W, Y = y => mid - clamp(y, -1.05, 1.05) * (mid - 2 * d);
      g.clearRect(0, 0, W, H2);
      g.fillStyle = C.line2;
      for (let x = 0; x < W; x += 4 * d) g.fillRect(x, Math.round(mid), 2 * d, d);
      g.fillRect(Math.round(W / 2), 0, d, H2);
      g.beginPath();
      for (let i = 0; i <= 96; i++) { const x = i / 48 - 1, y = m.f(k * x) / n; i ? g.lineTo(X(x), Y(y)) : g.moveTo(X(x), Y(y)); }
      g.strokeStyle = C.ink; g.lineWidth = 1.25 * d; g.lineJoin = 'round'; g.stroke();
      g.globalAlpha = .18; g.lineTo(W, mid); g.lineTo(0, mid); g.fillStyle = C.accent; g.fill(); g.globalAlpha = 1;
      GX.ui.baseline(g, W, H2);
    },
  },
});
})();
