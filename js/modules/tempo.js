/* 10 TEMPO · BPM, time signature, count-in, click level, tap tempo, metronome start/stop.
   The clock lives in core/transport.js; this module is its panel and its click voice. */
(() => {
'use strict';
const T = GX.transport;
let tapBtn, playBtn, flashUntil = 0, lastBeat = -1;

function blip(c, f, dur, noise) {
  const sr = c.sampleRate, n = Math.floor(sr * dur), b = c.createBuffer(1, n, sr), d = b.getChannelData(0);
  for (let i = 0; i < n; i++) {
    const t = i / sr;
    d[i] = (Math.sin(2 * Math.PI * f * t) + .35 * Math.sin(2 * Math.PI * f * 2.01 * t)) * Math.exp(-t / (dur / 5)) * Math.min(1, t / .0005) * .5
      + noise * (Math.random() * 2 - 1) * Math.exp(-t / .0015);
  }
  return b;
}
async function toggle() {
  if (T.playing) { T.stop(); return; }
  if (!(await GX.app.power(true))) return;
  T.start(GX.engine.ctx);
}
function tap() {
  const bpm = T.tap();
  if (bpm) GX.app.setParam('tempo', 'bpm', bpm);
  flashUntil = performance.now() + 90;
}

GX.module({
  id: 'tempo', name: 'Tempo', tag: 'TP', kind: 'panel', order: 95,
  params: {
    bpm:   { l: 'BPM',   min: 30, max: 300, def: 120, step: 1, unit: 'bpm' },
    beats: { l: 'Beats', min: 1, max: 12, def: 4, step: 1, f: v => v + '/4' },
    count: { l: 'Count', opts: ['OFF', '1 BAR', '2 BAR'], def: 1 },
    click: { l: 'Click', min: 0, max: 1, def: .6, f: v => v < .005 ? 'OFF' : Math.round(v * 100) + '%' },
  },
  keys: { Space: toggle, KeyT: tap },
  change(v) { T.set({ bpm: v.bpm, beats: v.beats, count: v.count }); },
  create(a) {
    const c = a.ctx, out = a.gain(1);
    out.connect(a.aux);
    const buf = { accent: blip(c, 1760, .05, .4), beat: blip(c, 1175, .04, .25), cAccent: blip(c, 2350, .07, .6), cBeat: blip(c, 1568, .06, .45) };
    let level = .6;
    a.on('beat:schedule', ev => {
      const g = ev.count ? Math.max(level, .5) : level;
      if (g < .005) return;
      const s = c.createBufferSource(), v = c.createGain();
      s.buffer = ev.count ? (ev.pos ? buf.cBeat : buf.cAccent) : (ev.pos ? buf.beat : buf.accent);
      v.gain.value = g * g * (ev.pos ? .8 : 1);
      s.connect(v).connect(out);
      s.start(ev.t);
      s.onended = () => v.disconnect();
    });
    return { set(v) { level = v.click; } };
  },
  cells(ui) {
    tapBtn = ui.button('Tap tempo (T)', 'dot', tap);
    playBtn = ui.button('Start / stop metronome (Space)', 'play', toggle);
    return [ui.cell('Tap', tapBtn, 'T'), ui.cell('Play', playBtn, 'SPC')];
  },
  tick(rt) {
    const b = T.beat, now = rt.now;
    if (b && b.i !== lastBeat) { lastBeat = b.i; if (!b.pos || b.count) flashUntil = now + 90; }
    if (!b) lastBeat = -1;
    tapBtn.classList.toggle('flash', now < flashUntil);
    if (playBtn.classList.contains('on') !== T.playing) {
      playBtn.classList.toggle('on', T.playing);
      playBtn.innerHTML = GX.ui.icon(T.playing ? 'stop' : 'play');
    }
  },
  vis: {
    live: true,
    draw(g, W, H, rt) {
      const C = rt.C, d = rt.d, n = rt.v.beats, b = T.beat, gap = 4 * d, w = (W - gap * (n - 1)) / n;
      g.clearRect(0, 0, W, H);
      for (let i = 0; i < n; i++) {
        const x = Math.round(i * (w + gap)), lit = b && b.pos === i;
        g.fillStyle = lit ? (b.count ? C.accent : C.ink) : C.track;
        g.fillRect(x, i ? 6 * d : 2 * d, Math.round(w), H - (i ? 7 : 3) * d);
        if (lit && b.count) {
          g.fillStyle = C.panel; g.font = `600 ${11 * d}px ui-monospace,Menlo,Consolas,monospace`;
          g.textBaseline = 'middle'; g.textAlign = 'center';
          g.fillText(String(b.n), x + w / 2, H / 2 + d); g.textAlign = 'left';
        }
      }
    },
  },
});
})();
