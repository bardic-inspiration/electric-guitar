/* GX-01 · transport: tempo clock with look-ahead scheduling, count-in and tap tempo.
   It makes no sound itself. Listeners schedule audio from events:
     'tempo'          (T)                    bpm / beats / count-in changed
     'beat:schedule'  ({ t, i, pos, count })  a beat at audio time t (count = part of the count-in)
     'transport'      (playing)               started / stopped
   Future modules (looper, synced LFOs) can hook in the same way. */
(() => {
'use strict';
const { clamp } = GX.util;
const T = GX.transport = { bpm: 120, beats: 4, count: 1, playing: false, queue: [], beat: null, countN: 0 };
let timer = 0, next = 0, idx = 0, ctx = null, taps = [];

T.set = o => {
  let dirty = false;
  for (const k in o) if (T[k] !== o[k]) { T[k] = o[k]; dirty = true; }
  if (dirty) GX.emit('tempo', T);
};
T.spb = () => 60 / T.bpm;

function schedule() {
  const ahead = ctx.currentTime + .12;
  while (next < ahead) {
    const ev = { t: next, i: idx, pos: idx % T.beats, count: idx < T.countN };
    ev.n = ev.count ? ev.pos + 1 : 0;
    T.queue.push(ev);
    GX.emit('beat:schedule', ev);
    next += T.spb(); idx++;
  }
}

T.start = c => {
  if (T.playing) return;
  ctx = c; idx = 0; next = c.currentTime + .08;
  T.countN = T.count * T.beats;
  T.queue.length = 0; T.beat = null; T.playing = true;
  schedule(); timer = setInterval(schedule, 25);
  GX.emit('transport', true);
};
T.stop = () => {
  if (!T.playing) return;
  clearInterval(timer); T.playing = false; T.queue.length = 0; T.beat = null;
  GX.emit('transport', false);
};

/* Called every frame with the audio clock; returns the beat currently sounding (or null). */
T.poll = now => {
  while (T.queue.length && T.queue[0].t <= now) T.beat = T.queue.shift();
  if (!T.playing) T.beat = null;
  return T.beat;
};

T.tap = () => {
  const t = performance.now();
  if (taps.length && t - taps[taps.length - 1] > 2000) taps = [];
  taps.push(t);
  if (taps.length > 5) taps.shift();
  if (taps.length < 2) return null;
  return Math.round(clamp(60000 * (taps.length - 1) / (taps[taps.length - 1] - taps[0]), 30, 300));
};
})();
