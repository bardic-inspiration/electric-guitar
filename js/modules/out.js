/* 11 OUT · master volume, stereo meters, limiter indicator, mute. */
(() => {
'use strict';
const { db, todb } = GX.util;
let meter, limLed, muteBtn, lvL = 0, lvR = 0, limT = -1e9, frame = 0;
const hist = new Float32Array(240);
let hi = 0;
const toggleMute = () => GX.app.setMute(!GX.app.muted());

GX.module({
  id: 'out', name: 'Output', tag: 'OUT', kind: 'out', order: 100,
  params: {
    vol: { l: 'Volume', min: -60, max: 6, def: -3, unit: 'dB', step: .5, f: v => v <= -59.9 ? '−∞' : GX.fmt.dB(v) },
  },
  keys: { KeyM: toggleMute, Escape: toggleMute },
  create(a) {
    const g = a.gain(1);
    return { input: g, output: g, set(v) { a.glide(g.gain, v.vol <= -59.9 ? 0 : db(v.vol), .02); } };
  },
  cells(ui) {
    meter = ui.meter(['L', 'R'], { floor: -48, hot: -6 });
    this.lv = ui.cell('Level', meter, '−∞ dB', true);
    limLed = ui.led();
    muteBtn = ui.button('Mute output (M)', 'mute', toggleMute);
    return [this.lv, ui.cell('Limit', limLed, ''), ui.cell('Mute', muteBtn, 'M')];
  },
  tick(rt) {
    const E = rt.E, live = rt.live;
    lvL = GX.ui.peak(live && E.taps.L, lvL); lvR = GX.ui.peak(live && E.taps.R, lvR);
    meter.set(0, lvL); meter.set(1, lvR);
    if (live && E.gr < .98) limT = rt.now;
    limLed.classList.toggle('on', rt.now - limT < 250);
    muteBtn.classList.toggle('on', GX.app.muted());
    hist[hi = (hi + 1) % hist.length] = Math.max(lvL, lvR);
    if ((++frame & 7) === 0) {
      const p = todb(Math.max(lvL, lvR));
      this.lv.val.textContent = p < -60 ? '−∞ dB' : (p < 0 ? '−' : '+') + Math.abs(p).toFixed(1) + ' dB';
    }
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      // level history (last ~4 s), −48..0 dBFS
      const C = rt.C, d = rt.d, n = hist.length, Y = v => H - d - Math.max(0, Math.min(1, (todb(v) + 48) / 48)) * (H - 3 * d);
      g.clearRect(0, 0, W, H);
      g.fillStyle = C.line2;
      for (let x = 0; x < W; x += 4 * d) g.fillRect(x, Math.round(Y(db(-6))), 2 * d, d);
      g.beginPath(); g.moveTo(0, H);
      for (let i = 0; i < n; i++) g.lineTo(i / (n - 1) * W, Y(hist[(hi + 1 + i) % n]));
      g.lineTo(W, H); g.closePath();
      g.globalAlpha = .18; g.fillStyle = C.accent; g.fill(); g.globalAlpha = 1;
      g.beginPath();
      for (let i = 0; i < n; i++) { const y = Y(hist[(hi + 1 + i) % n]); i ? g.lineTo(i / (n - 1) * W, y) : g.moveTo(0, y); }
      g.strokeStyle = C.ink; g.lineWidth = 1.25 * d; g.stroke();
      GX.ui.baseline(g, W, H);
    },
  },
});
})();
