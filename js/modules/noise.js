/* 01 NOISE · noise gate with hysteresis and hold, zero latency (AudioWorklet). */
(() => {
'use strict';
const { todb } = GX.util;
let led;

GX.module({
  id: 'noise', name: 'Noise', tag: 'NS', order: 10, on: true,
  params: {
    thresh:  { l: 'Thresh',  min: -90, max: -20, def: -62, unit: 'dB', step: .5 },
    release: { l: 'Release', min: 10, max: 1000, def: 120, unit: 'ms', scale: 'log' },
    depth:   { l: 'Depth',   min: 6, max: 90, def: 60, unit: 'dB', f: v => '−' + Math.round(v) + 'dB' },
  },
  presets: [
    { name: 'Light',     v: { thresh: -72, release: 220, depth: 24 } },
    { name: 'Medium',    v: { thresh: -62, release: 120, depth: 60 } },
    { name: 'Heavy',     v: { thresh: -52, release: 80, depth: 80 } },
    { name: 'High Gain', v: { thresh: -48, release: 35, depth: 90 } },
    { name: 'Swell',     v: { thresh: -40, release: 400, depth: 90 } },
  ],
  worklet: function () {
    class Gate extends AudioWorkletProcessor {
      static get parameterDescriptors() {
        return [
          { name: 'thresh', defaultValue: -62, minValue: -120, maxValue: 0, automationRate: 'k-rate' },
          { name: 'release', defaultValue: 120, minValue: 1, maxValue: 5000, automationRate: 'k-rate' },
          { name: 'depth', defaultValue: 60, minValue: 0, maxValue: 120, automationRate: 'k-rate' },
        ];
      }
      constructor() { super(); this.env = 0; this.g = 1; this.hold = 0; this.open = false; this.n = 0; this.pk = 0; }
      process([inp], [out], P) {
        if (!inp.length) { for (const o of out) o.fill(0); return true; }
        const fs = sampleRate, N = out[0].length, C = out.length;
        const thO = Math.pow(10, P.thresh[0] / 20), thC = thO * .5;            // 6 dB hysteresis
        const floor = Math.pow(10, -P.depth[0] / 20);
        const envRel = Math.exp(-1 / (fs * .012)), atk = 1 - Math.exp(-1 / (fs * .0006));
        const rel = 1 - Math.exp(-1 / (fs * P.release[0] / 1000)), holdN = fs * .03;
        let env = this.env, g = this.g, hold = this.hold, open = this.open, pk = this.pk;
        for (let i = 0; i < N; i++) {
          let a = 0;
          for (let c = 0; c < inp.length; c++) { const v = inp[c][i]; const m = v < 0 ? -v : v; if (m > a) a = m; }
          env = a > env ? a : env * envRel;
          if (env > pk) pk = env;
          if (env > thO) { open = true; hold = holdN; }
          else if (env < thC) { if (hold > 0) hold--; else open = false; }
          const target = open ? 1 : floor;
          g += (target - g) * (target > g ? atk : rel);
          for (let c = 0; c < C; c++) out[c][i] = (inp[c] || inp[0])[i] * g;
        }
        this.env = env; this.g = g; this.hold = hold; this.open = open;
        if ((++this.n & 7) === 0) { this.port.postMessage([pk, g, open]); pk = 0; }
        this.pk = pk;
        return true;
      }
    }
    registerProcessor('gx-gate', Gate);
  },
  create(a) {
    const n = a.worklet('gx-gate');
    const inst = { input: n, output: n, env: 0, gain: 1, open: true };
    n.port.onmessage = e => { [inst.env, inst.gain, inst.open] = e.data; };
    inst.set = v => {
      const p = n.parameters;
      a.glide(p.get('thresh'), v.thresh, .01); a.glide(p.get('release'), v.release, .01); a.glide(p.get('depth'), v.depth, .01);
    };
    return inst;
  },
  cells(ui) { led = ui.led(); this.st = ui.cell('Gate', led, '—'); return [this.st]; },
  tick(rt) {
    const open = rt.live && rt.on && rt.inst.open;
    led.classList.toggle('on', !!open);
    const s = !rt.live || !rt.on ? '—' : open ? 'OPEN' : 'SHUT';
    if (this.st.val.textContent !== s) this.st.val.textContent = s;
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      const C = rt.C, d = rt.d, X = v => Math.round((v + 96) / 96 * W);
      g.clearRect(0, 0, W, H);
      const y = Math.round(H * .3), h = Math.round(H * .4);
      g.fillStyle = C.track; g.fillRect(0, y, W, h);
      if (rt.live && rt.on) {
        g.fillStyle = rt.inst.open ? C.ink : C.ink2; g.globalAlpha = .55;
        g.fillRect(0, y, Math.max(0, X(todb(rt.inst.env))), h); g.globalAlpha = 1;
        g.globalAlpha = .25; g.fillStyle = C.accent;
        g.fillRect(0, y + h + 2 * d, Math.round(W * rt.inst.gain), 2 * d); g.globalAlpha = 1;
      }
      g.fillStyle = C.accent; g.fillRect(X(rt.v.thresh) - d, 0, 2 * d, H);
      g.fillStyle = C.line2;
      for (const v of [-80, -60, -40, -20]) g.fillRect(X(v), H - 3 * d, d, 3 * d);
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
