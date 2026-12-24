/* 06 CAB · speaker cabinet + mic simulation (resonance, box notch, presence, steep top roll-off).
   Essential when going direct into speakers: it turns raw clipping into an "amp in a room" sound. */
(() => {
'use strict';
const MODELS = [
  /* 1x12 open-back combo */ { res: [120, 3, 1.2], box: [650, -3, 1], pres: [2600, 4, 1.4], q: 1.5 },
  /* 2x12 */                  { res: [105, 4, 1.4], box: [520, -4, 1.1], pres: [2200, 4, 1.2], q: 2 },
  /* 4x12 closed-back */      { res: [92, 6, 1.6], box: [420, -5, 1.2], pres: [1900, 5, 1.1], q: 3 },
  /* vintage alnico */        { res: [130, 2, 1], box: [800, -2, .9], pres: [3000, 3, 1.5], q: 1 },
];
// mic: 0 = off-axis/edge (dark) … 1 = on-axis/centre (bright)
const bands = v => {
  const m = MODELS[v.model], hc = v.highcut * (.8 + .4 * v.mic);
  return [
    { type: 'highpass', f: v.lowcut, Q: -3 },
    { type: 'peaking', f: m.res[0], Q: m.res[2], g: m.res[1] },
    { type: 'peaking', f: m.box[0], Q: m.box[2], g: m.box[1] },
    { type: 'peaking', f: m.pres[0] * (.85 + .3 * v.mic), Q: m.pres[2], g: m.pres[1] - 3 + 6 * v.mic },
    { type: 'lowpass', f: hc, Q: m.q },
    { type: 'lowpass', f: hc * 1.15, Q: -6 },
    { type: 'peaking', f: Math.min(hc * 1.7, 16000), Q: 2, g: -10 },
  ];
};

GX.module({
  id: 'cab', name: 'Cab', tag: 'CB', order: 60, on: true,
  params: {
    model:   { l: 'Model',  opts: ['1X12', '2X12', '4X12', 'VINT'], def: 0 },
    mic:     { l: 'Mic',    min: 0, max: 1, def: .5, f: v => v < .2 ? 'EDGE' : v > .8 ? 'CTR' : Math.round(v * 100) + '%' },
    lowcut:  { l: 'Lo Cut', min: 30, max: 300, def: 75, unit: 'Hz', scale: 'log' },
    highcut: { l: 'Hi Cut', min: 2000, max: 12000, def: 5500, unit: 'Hz', scale: 'log' },
    mix:     { l: 'Mix',    min: 0, max: 1, def: 1, unit: '%' },
  },
  presets: [
    { name: 'Combo 1x12',   v: { model: 0, mic: .55, lowcut: 75, highcut: 5800, mix: 1 } },
    { name: 'Open 2x12',    v: { model: 1, mic: .5, lowcut: 70, highcut: 5500, mix: 1 } },
    { name: 'Closed 4x12',  v: { model: 2, mic: .45, lowcut: 65, highcut: 5000, mix: 1 } },
    { name: 'Vintage',      v: { model: 3, mic: .35, lowcut: 90, highcut: 4500, mix: 1 } },
    { name: 'Bright Clean', v: { model: 0, mic: .85, lowcut: 85, highcut: 8000, mix: .85 } },
    { name: 'Dark Jazz',    v: { model: 1, mic: .1, lowcut: 60, highcut: 3200, mix: 1 } },
  ],
  create(a) {
    const input = a.gain(1), output = a.gain(1), wet = a.gain(1), dry = a.gain(0);
    const init = bands({ model: 0, mic: .5, lowcut: 75, highcut: 5500 });
    const f = init.map(b => a.bq(b.type, b.f, b.Q, b.g));
    f.reduce((p, n) => p.connect(n), input).connect(wet).connect(output);
    input.connect(dry).connect(output);
    return {
      input, output,
      set(v) {
        bands(v).forEach((b, i) => { a.glide(f[i].frequency, b.f, .02); a.glide(f[i].Q, b.Q, .02); a.glide(f[i].gain, b.g || 0, .02); });
        a.glide(wet.gain, v.mix, .02); a.glide(dry.gain, 1 - v.mix, .02);
      },
    };
  },
  vis: {
    draw(g, W, H, rt) {
      g.clearRect(0, 0, W, H);
      GX.ui.plotResp(g, W, H, GX.ui.response(bands(rt.v), GX.ui.freqs(Math.max(2, Math.floor(W / (2 * rt.d))))), 24);
    },
  },
});
})();
