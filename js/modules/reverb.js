/* 09 REVERB · room / hall / plate / spring from synthesised stereo impulse responses
   (frequency-dependent decay, early reflections, spring "drip" chirps), click-free IR swaps, trails. */
(() => {
'use strict';
const TYPES = ['ROOM', 'HALL', 'PLATE', 'SPRING'];
const CFG = [
  { er: 1, erN: 16, erSpan: .03, build: .003, bright: .55 },
  { er: .6, erN: 26, erSpan: .085, build: .03, bright: .45 },
  { er: 0, build: .001, bright: .9 },
  { er: 0, build: .002, bright: .45, spring: true },
];

function makeIR(ctx, type, decay, tone) {
  const sr = ctx.sampleRate, cfg = CFG[type];
  const len = Math.max(64, Math.floor(sr * Math.min(12, decay * 1.25 + .1)));
  const buf = ctx.createBuffer(2, len, sr);
  for (let ch = 0; ch < 2; ch++) {
    const d = buf.getChannelData(ch);
    const k = Math.exp(-6.9078 / (decay * sr));                         // −60 dB at `decay`
    const b0 = Math.min(.98, .15 + .8 * (cfg.bright * .5 + tone * .5));  // initial brightness
    const b1 = b0 * (.06 + .3 * tone);                                  // highs die faster than lows
    const bk = Math.pow(b1 / b0, 1 / (decay * sr)), bu = Math.max(1, cfg.build * sr);
    let env = 1, b = b0, l1 = 0, l2 = 0, rms = 0;
    for (let i = 0; i < len; i++) {
      const n = Math.random() * 2 - 1;
      l1 += b * (n - l1); l2 += b * (l1 - l2);
      d[i] = l2 * env * (1 - Math.exp(-i / bu)) * (cfg.spring ? .45 : 1);
      if (i < 2048) rms += l2 * l2;
      env *= k; if (b > b1) b *= bk;
    }
    rms = Math.sqrt(rms / Math.min(len, 2048));
    if (cfg.er) for (let j = 0; j < cfg.erN; j++) {                    // early reflections
      const t = .0015 + Math.random() * cfg.erSpan, i0 = Math.floor(t * sr);
      const amp = (Math.random() < .5 ? -1 : 1) * cfg.er * rms * 8 * (1 - t / (cfg.erSpan * 1.4)) * (.4 + .6 * Math.random());
      for (let m = 0; m < 12 && i0 + m < len; m++) d[i0 + m] += amp * Math.exp(-m / 3);
    }
    if (cfg.spring) {                                                  // dispersive chirp train
      const P = ch ? .037 : .031, n = Math.floor(.02 * sr);
      for (let t0 = .004 + ch * .003; t0 < len / sr; t0 += P * (.9 + .2 * Math.random())) {
        const amp = Math.exp(-6.9 * t0 / decay) * rms * 5, i0 = Math.floor(t0 * sr);
        let ph = 0;
        for (let m = 0; m < n && i0 + m < len; m++) {
          const u = m / n;
          ph += 2 * Math.PI * 3200 * Math.pow(380 / 3200, u) / sr;
          d[i0 + m] += amp * Math.sin(ph) * Math.sin(Math.PI * u) * (1 - .5 * u);
        }
      }
    }
    let e = 0;
    for (let i = 0; i < len; i++) e += d[i] * d[i];
    const s = .9 / Math.sqrt(e || 1);
    for (let i = 0; i < len; i++) d[i] *= s;
  }
  return buf;
}

GX.module({
  id: 'reverb', name: 'Reverb', tag: 'RV', order: 90, on: true,
  params: {
    type:  { l: 'Type',  opts: TYPES, def: 0 },
    decay: { l: 'Decay', min: .2, max: 10, def: 1.2, unit: 's', scale: 'log' },
    pre:   { l: 'Pre',   min: 0, max: 150, def: 10, unit: 'ms', step: 1 },
    tone:  { l: 'Tone',  min: 0, max: 1, def: .55, unit: '%' },
    mix:   { l: 'Mix',   min: 0, max: 1, def: .22, unit: '%' },
  },
  presets: [
    { name: 'Small Room', v: { type: 0, decay: .6, pre: 4, tone: .5, mix: .2 } },
    { name: 'Studio',     v: { type: 0, decay: 1.1, pre: 10, tone: .6, mix: .22 } },
    { name: 'Hall',       v: { type: 1, decay: 2.6, pre: 25, tone: .5, mix: .28 } },
    { name: 'Cathedral',  v: { type: 1, decay: 7, pre: 45, tone: .4, mix: .35 } },
    { name: 'Plate',      v: { type: 2, decay: 1.8, pre: 12, tone: .7, mix: .25 } },
    { name: 'Spring',     v: { type: 3, decay: 2.2, pre: 0, tone: .55, mix: .3 } },
    { name: 'Ambient',    v: { type: 1, decay: 9.5, pre: 70, tone: .35, mix: .5 } },
  ],
  create(a) {
    const c = a.ctx, input = a.gain(1), output = a.gain(1);
    const send = a.gain(1), hp = a.bq('highpass', 140, -3), pre = c.createDelay(.5), lp = a.bq('lowpass', 8000, -3), wet = a.gain(0);
    const cv = [c.createConvolver(), c.createConvolver()], cg = [a.gain(1), a.gain(0)];
    input.connect(output);
    input.connect(send).connect(hp).connect(pre);
    for (let i = 0; i < 2; i++) { cv[i].normalize = false; pre.connect(cv[i]).connect(cg[i]).connect(lp); }
    lp.connect(wet).connect(output);
    let cur = 0, key = '', timer = 0, first = true;
    const load = v => {
      const k = v.type + '|' + v.decay.toFixed(3) + '|' + v.tone.toFixed(3);
      if (k === key) return;
      key = k;
      const ir = makeIR(c, v.type, v.decay, v.tone);
      if (first) { cv[cur].buffer = ir; first = false; return; }
      const nx = 1 - cur;
      cv[nx].buffer = ir;
      a.glide(cg[cur].gain, 0, .03); a.glide(cg[nx].gain, 1, .03);
      cur = nx;
    };
    return {
      input, output,
      set(v) {
        a.glide(pre.delayTime, v.pre / 1000, .02);
        a.glide(lp.frequency, 2500 * Math.pow(6, v.tone), .02);
        a.glide(wet.gain, v.mix, .02);
        clearTimeout(timer);
        if (first) load(v); else timer = setTimeout(() => load(v), 90);
      },
      enable(on) { a.glide(send.gain, on ? 1 : 0, .01); },
    };
  },
  vis: {
    draw(g, W, H, rt) {
      const C = rt.C, d = rt.d, v = rt.v, cfg = CFG[v.type], span = Math.max(1.5, Math.min(12, v.decay * 1.3));
      const top = 2 * d, bot = H - d, X = t => d + (W - 3 * d) * t / span, Y = h => bot - (bot - top) * h, p0 = v.pre / 1000;
      g.clearRect(0, 0, W, H);
      g.fillStyle = C.ink; g.fillRect(Math.round(X(0)), top, 2 * d, bot - top);
      const peak = .3 + .65 * Math.min(1, v.mix * 1.6);
      g.beginPath(); g.moveTo(X(p0), bot);
      for (let i = 0; i <= 64; i++) {
        const t = span * i / 64, build = 1 - Math.exp(-t / Math.max(.002, cfg.build * 3));
        g.lineTo(X(p0 + t), Y(peak * build * Math.exp(-6.9 * t / v.decay)));
      }
      g.lineTo(X(span), bot); g.closePath();
      g.globalAlpha = .18 + .25 * v.tone; g.fillStyle = C.accent; g.fill(); g.globalAlpha = 1;
      g.strokeStyle = C.ink; g.lineWidth = 1.25 * d; g.stroke();
      if (cfg.er) { g.fillStyle = C.accent; for (let j = 0; j < 7; j++) { const t = p0 + cfg.erSpan * (j + .5) / 7; g.fillRect(Math.round(X(t)), Y(peak * (.95 - j * .08)), d, bot - Y(peak * (.95 - j * .08))); } }
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
