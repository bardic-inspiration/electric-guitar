/* 00 IN · input trim, level meter with target zone, clip indicator, tuner. */
(() => {
'use strict';
const { db, todb } = GX.util;
let meter, clip, clipT = -1e9, lvl = 0, frame = 0, buf = null;
const tune = GX.tune = { name: null, cents: 0, f: 0, t: 0 };

GX.module({
  id: 'in', name: 'Input', tag: 'IN', kind: 'in', order: 0,
  params: {
    gain: { l: 'Gain', min: -12, max: 24, def: 0, unit: 'dB', step: .5 },
  },
  create(a) {
    const g = a.gain(1);
    return { input: g, output: g, set(v) { a.glide(g.gain, db(v.gain), .02); } };
  },
  cells(ui) {
    meter = ui.meter(['IN'], { floor: -60, zone: [-18, -6], hot: -3 });
    const lv = ui.cell('Level', meter, '−∞ dB', true);
    clip = ui.led();
    const cl = ui.cell('Clip', clip, '');
    cl.addEventListener('click', () => { clipT = -1e9; });
    this.lv = lv;
    return [lv, cl];
  },
  tick(rt) {
    const an = rt.live && rt.E.taps.in;
    this.level = lvl = GX.ui.peak(an, lvl, .9);
    meter.set(0, lvl);
    if (lvl > .98) clipT = rt.now;
    clip.classList.toggle('on', rt.now - clipT < 1500);
    if ((++frame & 7) === 0) {
      const p = todb(lvl);
      this.lv.val.textContent = p < -60 ? '−∞ dB' : (p < 0 ? '−' : '+') + Math.abs(p).toFixed(1) + ' dB';
    }
    // tuner: ~15 Hz
    if (an && (frame & 3) === 0) {
      if (!buf) buf = new Float32Array(an.fftSize);
      an.getFloatTimeDomainData(buf);
      const r = GX.pitch(buf, rt.E.ctx.sampleRate);
      if (r) {
        if (tune.name === r.name && rt.now - tune.t < 300) { tune.cents += (r.cents - tune.cents) * .45; tune.f += (r.f - tune.f) * .45; }
        else { tune.name = r.name; tune.cents = r.cents; tune.f = r.f; }
        tune.t = rt.now;
      } else if (rt.now - tune.t > 450) tune.name = null;
    }
    if (!an) tune.name = null;
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      const C = rt.C, d = rt.d, x0 = 46 * d, w = W - x0 - d, mid = x0 + w / 2;
      g.clearRect(0, 0, W, H);
      const on = !!tune.name, c = on ? tune.cents : 0, ok = on && Math.abs(c) < 3;
      g.font = `600 ${13 * d}px ui-monospace,Menlo,Consolas,monospace`;
      g.textBaseline = 'middle';
      g.fillStyle = on ? (ok ? C.accent : C.ink) : C.line2;
      g.fillText(on ? tune.name : '—', 0, H / 2 + d);
      g.fillStyle = C.line2;
      for (let k = -5; k <= 5; k++) {
        const x = Math.round(mid + k * w / 10), h = k === 0 ? H - 4 * d : k % 5 === 0 ? H * .5 : H * .3;
        g.fillRect(x, (H - h) / 2, d, h);
      }
      if (on) {
        const x = Math.round(mid + Math.max(-50, Math.min(50, c)) / 50 * w / 2);
        g.fillStyle = ok ? C.accent : C.ink;
        g.fillRect(x - d, 0, 2 * d, H);
      }
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
