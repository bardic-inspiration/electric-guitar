/* 05 EQ · low shelf, sweepable mid, high shelf, output level. */
(() => {
'use strict';
const { db } = GX.util;
const bands = v => [
  { type: 'lowshelf', f: 110, Q: 1, g: v.low },
  { type: 'peaking', f: v.freq, Q: .9, g: v.mid },
  { type: 'highshelf', f: 3200, Q: 1, g: v.high },
];

GX.module({
  id: 'eq', name: 'EQ', tag: 'EQ', order: 50,
  params: {
    low:   { l: 'Low',   min: -12, max: 12, def: 0, unit: 'dB', step: .5 },
    mid:   { l: 'Mid',   min: -12, max: 12, def: 0, unit: 'dB', step: .5 },
    freq:  { l: 'Freq',  min: 200, max: 5000, def: 800, unit: 'Hz', scale: 'log' },
    high:  { l: 'High',  min: -12, max: 12, def: 0, unit: 'dB', step: .5 },
    level: { l: 'Level', min: -12, max: 12, def: 0, unit: 'dB', step: .5 },
  },
  presets: [
    { name: 'Flat',        v: {} },
    { name: 'Scoop',       v: { low: 4, mid: -7, freq: 650, high: 4, level: 1 } },
    { name: 'Mid Push',    v: { low: -1, mid: 5, freq: 900, high: 0, level: -2 } },
    { name: 'Cut Through', v: { low: -3, mid: 4, freq: 1600, high: 2, level: -1 } },
    { name: 'Bright',      v: { low: -2, mid: 0, freq: 800, high: 6, level: -1 } },
    { name: 'Warm',        v: { low: 3, mid: 1, freq: 400, high: -5, level: 0 } },
    { name: 'Lo-Fi Radio', v: { low: -12, mid: 9, freq: 1200, high: -12, level: -4 } },
  ],
  create(a) {
    const input = a.gain(1), output = a.gain(1);
    const f = bands({ low: 0, mid: 0, freq: 800, high: 0 }).map(b => a.bq(b.type, b.f, b.Q, b.g));
    input.connect(f[0]).connect(f[1]).connect(f[2]).connect(output);
    return {
      input, output,
      set(v) {
        bands(v).forEach((b, i) => { a.glide(f[i].frequency, b.f, .02); a.glide(f[i].gain, b.g, .02); });
        a.glide(output.gain, db(v.level), .02);
      },
    };
  },
  vis: {
    draw(g, W, H, rt) {
      g.clearRect(0, 0, W, H);
      const s = GX.ui.response(bands(rt.v), GX.ui.freqs(Math.max(2, Math.floor(W / (2 * rt.d)))));
      for (let i = 0; i < s.length; i++) s[i] += rt.v.level;
      GX.ui.plotResp(g, W, H, s, 15);
    },
  },
});
})();
