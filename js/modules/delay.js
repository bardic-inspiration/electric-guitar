/* 08 DELAY · digital / tape / ping-pong echo, tempo sync, saturating feedback loop, spill-over trails. */
(() => {
'use strict';
const SYNC = ['OFF', '1/4', '1/8.', '1/8', '1/8T', '1/16', '1/4.', '1/2'];
const BEATS = [0, 1, .75, .5, 1 / 3, .25, 1.5, 2];
const MAX = 2.5;
const timeOf = v => Math.min(MAX, v.sync ? BEATS[v.sync] * GX.transport.spb() : v.time / 1000);
const SAT = new Float32Array(1025).map((_, i) => Math.tanh((i / 512 - 1) * 1.5) / 1.5);

GX.module({
  id: 'delay', name: 'Delay', tag: 'DL', order: 80,
  params: {
    mode: { l: 'Mode',  opts: ['DIGITAL', 'TAPE', 'PING'], def: 0 },
    time: { l: 'Time',  min: 20, max: 2000, def: 380, unit: 'ms', scale: 'log', dim: v => v.sync > 0, f: (t, v) => GX.fmt.ms(timeOf(v) * 1000) },
    sync: { l: 'Sync',  opts: SYNC, def: 0 },
    fdbk: { l: 'Fdbk',  min: 0, max: .98, def: .35, unit: '%' },
    tone: { l: 'Tone',  min: 0, max: 1, def: .6, unit: '%' },
    mix:  { l: 'Mix',   min: 0, max: 1, def: .3, unit: '%' },
  },
  presets: [
    { name: 'Slapback',      v: { mode: 0, time: 110, sync: 0, fdbk: .05, tone: .7, mix: .35 } },
    { name: 'Quarter',       v: { mode: 0, sync: 1, fdbk: .35, tone: .6, mix: .28 } },
    { name: 'Dotted Eighth', v: { mode: 0, sync: 2, fdbk: .4, tone: .55, mix: .3 } },
    { name: 'Tape Echo',     v: { mode: 1, time: 330, sync: 0, fdbk: .45, tone: .4, mix: .35 } },
    { name: 'Rockabilly',    v: { mode: 1, time: 140, sync: 0, fdbk: .15, tone: .5, mix: .4 } },
    { name: 'Ping-Pong',     v: { mode: 2, sync: 3, fdbk: .5, tone: .55, mix: .35 } },
    { name: 'Ambient Wash',  v: { mode: 1, time: 620, sync: 0, fdbk: .72, tone: .3, mix: .42 } },
  ],
  create(a) {
    const c = a.ctx, input = a.gain(1), output = a.gain(1);
    const send = a.gain(1); send.channelCount = 1; send.channelCountMode = 'explicit';
    const hp = a.bq('highpass', 90, -3), wet = a.gain(0), merge = c.createChannelMerger(2);
    input.connect(output);                                  // dry always passes
    input.connect(send).connect(hp);
    const dl = [], inG = [], lp = [], self = [], cross = [];
    for (let i = 0; i < 2; i++) {
      dl[i] = c.createDelay(MAX + .1); inG[i] = a.gain(1); lp[i] = a.bq('lowpass', 6000, -3);
      self[i] = a.gain(0); cross[i] = a.gain(0);
    }
    for (let i = 0; i < 2; i++) {
      const sat = a.shaper(SAT, 'none');
      hp.connect(inG[i]).connect(dl[i]);
      dl[i].connect(lp[i]).connect(sat);
      sat.connect(self[i]).connect(dl[i]);
      sat.connect(cross[i]).connect(dl[1 - i]);
      sat.connect(merge, 0, i);
    }
    merge.connect(wet).connect(output);
    // tape wow & flutter, modulating both delay lines
    const wow = c.createOscillator(), flut = c.createOscillator(), wowG = a.gain(0), flutG = a.gain(0);
    wow.frequency.value = .55; flut.frequency.value = 6.3;
    wow.connect(wowG); flut.connect(flutG);
    for (const d of dl) { wowG.connect(d.delayTime); flutG.connect(d.delayTime); }
    wow.start(); flut.start();

    let last = null;
    const inst = {
      input, output,
      set(v) {
        last = v;
        const t = timeOf(v), ping = v.mode === 2, tape = v.mode === 1, fb = v.fdbk;
        for (let i = 0; i < 2; i++) {
          a.glide(dl[i].delayTime, t, .06);
          a.glide(self[i].gain, ping ? 0 : fb, .02);
          a.glide(cross[i].gain, ping ? fb : 0, .02);
          a.glide(lp[i].frequency, tape ? 1200 * Math.pow(5, v.tone) : 2000 * Math.pow(8, v.tone), .02);
        }
        a.glide(inG[1].gain, ping ? 0 : 1, .02);
        a.glide(wowG.gain, tape ? .0012 : 0, .05); a.glide(flutG.gain, tape ? .00015 : 0, .05);
        a.glide(wet.gain, v.mix * (ping ? 1.1 : 1), .02);
      },
      enable(on) { a.glide(send.gain, on ? 1 : 0, .01); },   // bypass keeps the echoes ringing out
    };
    a.on('tempo', () => { if (last && last.sync) inst.set(last); });
    return inst;
  },
  vis: {
    draw(g, W, H, rt) {
      const C = rt.C, d = rt.d, v = rt.v, tm = timeOf(v), span = Math.max(1.2, Math.min(4, tm * 6));
      const top = 2 * d, bot = H - d, X = t => d + (W - 3 * d) * t / span, Y = h => bot - (bot - top) * h;
      g.clearRect(0, 0, W, H);
      g.fillStyle = C.ink; g.fillRect(Math.round(X(0)), top, 2 * d, bot - top);
      const ping = v.mode === 2;
      let h = Math.max(.08, v.mix) * .95;
      for (let k = 1, t = tm; t < span && h > .01; k++, t += tm, h *= v.fdbk) {
        g.fillStyle = ping && k % 2 === 0 ? C.ink2 : C.accent;
        g.fillRect(Math.round(X(t)), Y(h), 2 * d, bot - Y(h));
        if (v.fdbk < .01) break;
      }
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
