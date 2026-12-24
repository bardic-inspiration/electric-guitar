/* 07 MOD · chorus, flanger, phaser, vibrato, tremolo — one stereo AudioWorklet with
   cubic-interpolated delay lines, sample-accurate feedback and click-free type changes. */
(() => {
'use strict';
const TYPES = ['CHORUS', 'FLANGE', 'PHASER', 'VIBRATO', 'TREM'];

GX.module({
  id: 'mod', name: 'Mod', tag: 'MD', order: 70,
  params: {
    type:  { l: 'Type',  opts: TYPES, def: 0 },
    rate:  { l: 'Rate',  min: .05, max: 12, def: .8, unit: 'Hz', scale: 'log' },
    depth: { l: 'Depth', min: 0, max: 1, def: .5, unit: '%' },
    fdbk:  { l: 'Fdbk',  min: 0, max: 1, def: 0, unit: '%', lab: v => v.type === 4 ? 'Shape' : 'Fdbk', dim: v => v.type === 3 },
    mix:   { l: 'Mix',   min: 0, max: 1, def: .5, unit: '%', lab: v => v.type === 4 ? 'Spread' : 'Mix' },
  },
  presets: [
    { name: 'Chorus',      v: { type: 0, rate: .8, depth: .45, fdbk: 0, mix: .5 } },
    { name: 'Deep Chorus', v: { type: 0, rate: .35, depth: .85, fdbk: .2, mix: .55 } },
    { name: 'Flanger',     v: { type: 1, rate: .25, depth: .7, fdbk: .55, mix: .5 } },
    { name: 'Jet Flanger', v: { type: 1, rate: .12, depth: 1, fdbk: .85, mix: .5 } },
    { name: 'Phaser',      v: { type: 2, rate: .6, depth: .6, fdbk: .3, mix: .5 } },
    { name: 'Slow Phaser', v: { type: 2, rate: .15, depth: .8, fdbk: .6, mix: .5 } },
    { name: 'Vibrato',     v: { type: 3, rate: 5.5, depth: .35, fdbk: 0, mix: 1 } },
    { name: 'Tremolo',     v: { type: 4, rate: 5, depth: .6, fdbk: .1, mix: 0 } },
    { name: 'Chop Trem',   v: { type: 4, rate: 7, depth: 1, fdbk: .9, mix: 0 } },
    { name: 'Auto-Pan',    v: { type: 4, rate: 1.2, depth: .8, fdbk: .2, mix: 1 } },
  ],
  worklet: function () {
    const TAU = Math.PI * 2, SIZE = 16384, MASK = SIZE - 1;
    class Mod extends AudioWorkletProcessor {
      static get parameterDescriptors() {
        const k = (name, def, min, max) => ({ name, defaultValue: def, minValue: min, maxValue: max, automationRate: 'k-rate' });
        return [k('type', 0, 0, 4), k('rate', .8, .01, 20), k('depth', .5, 0, 1), k('fdbk', 0, 0, 1), k('mix', .5, 0, 1)];
      }
      constructor() {
        super();
        this.buf = [new Float32Array(SIZE), new Float32Array(SIZE)];
        this.ap = [new Float32Array(6), new Float32Array(6)];
        this.y = [0, 0]; this.w = 0; this.ph = 0; this.type = -1; this.xf = 1;
        this.d = .5; this.f = 0; this.m = .5;
      }
      read(c, ds) {
        const b = this.buf[c];
        let pos = this.w - ds; if (pos < 0) pos += SIZE;
        const i = Math.floor(pos), f = pos - i;
        const xm = b[(i - 1) & MASK], x0 = b[i & MASK], x1 = b[(i + 1) & MASK], x2 = b[(i + 2) & MASK];
        const c1 = .5 * (x1 - xm), c2 = xm - 2.5 * x0 + 2 * x1 - .5 * x2, c3 = .5 * (x2 - xm) + 1.5 * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
      }
      phase(c, x, s, depth, fb) {
        const lo = 180, hi = lo * Math.pow(2, 1 + depth * 4.5), fc = Math.min(lo * Math.pow(hi / lo, s), sampleRate * .45);
        const t = Math.tan(Math.PI * fc / sampleRate), a = (t - 1) / (t + 1), st = this.ap[c];
        let v = x + fb * .8 * this.y[c];
        for (let k = 0; k < 6; k++) { const y = a * v + st[k]; st[k] = v - a * y; v = y; }
        this.y[c] = v;
        return v;
      }
      process([inp], [out], P) {
        const oL = out[0], oR = out[1] || out[0], N = oL.length;
        if (!inp.length) { oL.fill(0); oR.fill(0); return true; }
        const fs = sampleRate, L = inp[0], R = inp[1] || inp[0], want = P.type[0] | 0;
        if (this.type < 0) this.type = want;
        this.d += (P.depth[0] - this.d) * .3; this.f += (P.fdbk[0] - this.f) * .3; this.m += (P.mix[0] - this.m) * .3;
        const dph = TAU * P.rate[0] / fs, depth = this.d, fb = this.f, mix = this.m;
        const wg = Math.sin(mix * Math.PI / 2), dg = Math.cos(mix * Math.PI / 2), xfStep = 1 / (fs * .012);
        for (let i = 0; i < N; i++) {
          // type change: fade the effect out to dry, switch, fade back in
          if (want !== this.type) { this.xf -= xfStep; if (this.xf <= 0) { this.xf = 0; this.type = want; this.ap[0].fill(0); this.ap[1].fill(0); this.y[0] = this.y[1] = 0; } }
          else if (this.xf < 1) this.xf = Math.min(1, this.xf + xfStep);
          const t = this.type;
          this.ph += dph; if (this.ph >= TAU) this.ph -= TAU;
          const ph = this.ph, xL = L[i], xR = R[i];
          let eL, eR, wL = 0, wR = 0, fbk = 0;
          if (t === 4) {                                     // tremolo: fdbk = shape, mix = stereo spread
            const sh = 1 + fb * 14, n = Math.tanh(sh);
            const lL = Math.tanh(Math.sin(ph) * sh) / n, lR = Math.tanh(Math.sin(ph + mix * Math.PI) * sh) / n;
            const mk = 1 + depth * .3;
            eL = xL * (1 - depth * (.5 - .5 * lL)) * mk; eR = xR * (1 - depth * (.5 - .5 * lR)) * mk;
          } else if (t === 2) {                              // phaser: 6 all-pass stages, regen
            const yL = this.phase(0, xL, .5 + .5 * Math.sin(ph), depth, fb), yR = this.phase(1, xR, .5 + .5 * Math.sin(ph + Math.PI / 2), depth, fb);
            eL = dg * xL + wg * yL; eR = dg * xR + wg * yR;
          } else {                                           // delay-line types
            let dL, dR;
            if (t === 0) { dL = .012 + depth * .004 * Math.sin(ph); dR = .012 + depth * .004 * Math.sin(ph + Math.PI / 2); fbk = fb * .6; }
            else if (t === 1) {
              const tri = p => 1 - 2 * Math.abs((p / TAU) % 1 * 2 - 1);
              dL = .00025 + depth * .006 * (.5 + .5 * tri(ph)); dR = .00025 + depth * .006 * (.5 + .5 * tri(ph + Math.PI / 2)); fbk = fb * .92;
            } else { const A = depth * .0025; dL = dR = .0005 + A + A * Math.sin(ph); }   // vibrato: kept as short as the sweep allows
            wL = this.read(0, dL * fs); wR = this.read(1, dR * fs);
            eL = dg * xL + wg * wL; eR = dg * xR + wg * wR;
          }
          this.buf[0][this.w] = xL + fbk * wL; this.buf[1][this.w] = xR + fbk * wR;
          this.w = (this.w + 1) & MASK;
          const k = this.xf;
          oL[i] = xL + (eL - xL) * k; oR[i] = xR + (eR - xR) * k;
        }
        return true;
      }
    }
    registerProcessor('gx-mod', Mod);
  },
  create(a) {
    const n = a.worklet('gx-mod', { outputChannelCount: [2] });
    let cur = null;
    return {
      input: n, output: n,
      // vibrato is fully wet, so its average delay is real latency; the other types keep the dry signal
      get latency() { return cur && cur.type === 3 && cur.mix > .5 ? .0005 + cur.depth * .0025 : 0; },
      set(v) {
        cur = v;
        const p = n.parameters;
        p.get('type').value = v.type;
        for (const k of ['rate', 'depth', 'fdbk', 'mix']) a.glide(p.get(k), v[k], .01);
      },
    };
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      // the modulation over the last 2 s, scrolling while running
      const C = rt.C, d = rt.d, v = rt.v, span = 2, t0 = rt.live && rt.on ? rt.E.now() : 0;
      const mid = H / 2, amp = (mid - 2 * d) * Math.max(.04, v.depth);
      const shape = p => {
        if (v.type === 4) { const sh = 1 + v.fdbk * 14; return Math.tanh(Math.sin(p) * sh) / Math.tanh(sh); }
        if (v.type === 1) return 1 - 2 * Math.abs((p / 6.2832) % 1 * 2 - 1);
        return Math.sin(p);
      };
      g.clearRect(0, 0, W, H);
      g.fillStyle = C.line2;
      for (let x = 0; x < W; x += 4 * d) g.fillRect(x, Math.round(mid), 2 * d, d);
      const curve = off => {
        g.beginPath();
        for (let i = 0; i <= 120; i++) { const t = t0 - span + span * i / 120, y = mid - shape(6.2832 * v.rate * t + off) * amp; i ? g.lineTo(i / 120 * W, y) : g.moveTo(0, y); }
        g.stroke();
      };
      g.lineWidth = 1.25 * d; g.lineJoin = 'round';
      if (v.type !== 3 && (v.type !== 4 || v.mix > .02)) { g.strokeStyle = C.accent; g.globalAlpha = .6; curve(v.type === 4 ? v.mix * Math.PI : Math.PI / 2); g.globalAlpha = 1; }
      g.strokeStyle = C.ink; curve(0);
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
