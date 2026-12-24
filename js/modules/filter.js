/* 03 FILTER · envelope / LFO swept state-variable filter (auto-wah, synth sweeps), AudioWorklet. */
(() => {
'use strict';
const MODES = ['LP', 'BP', 'HP', 'WAH'];

GX.module({
  id: 'filter', name: 'Filter', tag: 'FL', order: 30,
  params: {
    mode:  { l: 'Mode',  opts: MODES, def: 1 },
    freq:  { l: 'Freq',  min: 60, max: 3000, def: 300, unit: 'Hz', scale: 'log' },
    reso:  { l: 'Reso',  min: .5, max: 12, def: 4, unit: 'Q', scale: 'log' },
    env:   { l: 'Env',   min: -1, max: 1, def: .6, unit: '±%' },
    rate:  { l: 'Rate',  min: .05, max: 10, def: 1, unit: 'Hz', scale: 'log', dim: v => v.depth < .005 },
    depth: { l: 'LFO',   min: 0, max: 1, def: 0, unit: '%' },
  },
  presets: [
    { name: 'Auto-Wah',    v: { mode: 1, freq: 320, reso: 5, env: .7, depth: 0 } },
    { name: 'Funk Quack',  v: { mode: 3, freq: 260, reso: 6, env: .85, depth: 0 } },
    { name: 'Synth Sweep', v: { mode: 0, freq: 120, reso: 8, env: .9, depth: 0 } },
    { name: 'Down Sweep',  v: { mode: 1, freq: 1500, reso: 5, env: -.75, depth: 0 } },
    { name: 'Cocked Wah',  v: { mode: 3, freq: 900, reso: 5, env: 0, depth: 0 } },
    { name: 'Slow LFO',    v: { mode: 0, freq: 300, reso: 5, env: 0, rate: .25, depth: .75 } },
    { name: 'Throb',       v: { mode: 1, freq: 500, reso: 3, env: 0, rate: 4, depth: .5 } },
  ],
  worklet: function () {
    class Filter extends AudioWorkletProcessor {
      static get parameterDescriptors() {
        const k = (name, def, min, max) => ({ name, defaultValue: def, minValue: min, maxValue: max, automationRate: 'k-rate' });
        return [k('mode', 1, 0, 3), k('freq', 300, 20, 8000), k('q', 4, .3, 30), k('env', .6, -1, 1), k('rate', 1, .01, 20), k('depth', 0, 0, 1)];
      }
      constructor() { super(); this.s1 = [0, 0]; this.s2 = [0, 0]; this.e = 0; this.ph = 0; this.bo = -1; this.n = 0; }
      process([inp], [out], P) {
        if (!inp.length) { for (const o of out) o.fill(0); return true; }
        const fs = sampleRate, N = out[0].length, C = out.length, TAU = 6.283185307179586;
        const mode = P.mode[0] | 0, q = P.q[0], k = 1 / q, target = Math.log2(P.freq[0]);
        if (this.bo < 0) this.bo = target;
        const atk = 1 - Math.exp(-1 / (fs * .002)), rel = 1 - Math.exp(-1 / (fs * .09)), sm = 1 - Math.exp(-1 / (fs * .02));
        const dph = TAU * P.rate[0] / fs, depth = P.depth[0] * 3, envAmt = P.env[0] * 4, nyq = fs * .45;
        const comp = mode === 0 ? 1 / Math.sqrt(Math.max(1, q * .7)) : 1;
        let e = this.e, ph = this.ph, bo = this.bo, fc = 0;
        for (let i = 0; i < N; i++) {
          bo += (target - bo) * sm;
          let a = 0;
          for (let c = 0; c < inp.length; c++) { const v = inp[c][i]; const m = v < 0 ? -v : v; if (m > a) a = m; }
          e += (a - e) * (a > e ? atk : rel);
          ph += dph; if (ph > TAU) ph -= TAU;
          const lvl = Math.min(1.5, Math.sqrt(e * 3));
          fc = Math.pow(2, bo + envAmt * lvl + depth * (.5 - .5 * Math.cos(ph)));
          if (fc > nyq) fc = nyq; else if (fc < 20) fc = 20;
          const g = Math.tan(Math.PI * fc / fs), a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
          for (let c = 0; c < C; c++) {
            const x = (inp[c] || inp[0])[i], ic1 = this.s1[c], ic2 = this.s2[c];
            const v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            this.s1[c] = 2 * v1 - ic1; this.s2[c] = 2 * v2 - ic2;
            out[c][i] = mode === 0 ? v2 * comp : mode === 1 ? 1.6 * k * v1 : mode === 2 ? x - k * v1 - v2 : 1.8 * (k * v1 + .12 * v2);
          }
        }
        this.e = e; this.ph = ph; this.bo = bo;
        if ((++this.n & 3) === 0) this.port.postMessage(fc);
        return true;
      }
    }
    registerProcessor('gx-filter', Filter);
  },
  create(a) {
    const n = a.worklet('gx-filter');
    const inst = { input: n, output: n, fc: 0 };
    n.port.onmessage = e => { inst.fc = e.data; };
    inst.set = v => {
      const p = n.parameters;
      p.get('mode').value = v.mode;
      a.glide(p.get('freq'), v.freq, .005); a.glide(p.get('q'), v.reso, .01); a.glide(p.get('env'), v.env, .01);
      a.glide(p.get('rate'), v.rate, .01); a.glide(p.get('depth'), v.depth, .01);
    };
    return inst;
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      const v = rt.v, f = rt.live && rt.on && rt.inst.fc ? rt.inst.fc : v.freq, d = rt.d;
      const qdb = 20 * Math.log10(v.reso);
      const spec = [
        [{ type: 'lowpass', f, Q: qdb }],
        [{ type: 'bandpass', f, Q: v.reso }, { type: 'peaking', f, Q: .7, g: 4 }],
        [{ type: 'highpass', f, Q: qdb }],
        [{ type: 'peaking', f, Q: v.reso, g: 14 }, { type: 'lowpass', f: f * 4, Q: 0 }],
      ][v.mode];
      g.clearRect(0, 0, W, H);
      GX.ui.plotResp(g, W, H, GX.ui.response(spec, GX.ui.freqs(Math.max(2, Math.floor(W / (2 * d))))), 24);
      g.fillStyle = rt.C.accent;
      g.fillRect(Math.round(W * Math.log10(v.freq / 20) / 3), H - 4 * d, d, 4 * d);
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
