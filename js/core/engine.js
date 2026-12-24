/* GX-01 · audio engine: context, worklets, input stage, effect chain (slots), output stage, taps.

   source ─ split ─┬ ch1 ─┐
                   └ ch2 ─┴ mono ─ [in] ─ slot ─ slot ─ … ─ [out] ─ limiter ─ mute ─ pwr ─ speakers
                                                     aux (metronome) ─┘
   Every fx module sits in a slot: in → module → wet ─┬→ out      (crossfaded bypass; modules
                                       in → dry ──────┘            with enable() handle it themselves)

   Latency: nothing in the dry signal path buffers audio. The context is created directly on the chosen
   output device (so it runs at that device's native rate, no output resampling) with the smallest
   buffer the chosen BUF mode allows. Changing either rebuilds the context (E.teardown + E.build). */
(() => {
'use strict';
const { db } = GX.util;
const E = GX.engine = { ctx: null, inst: {}, slots: {}, taps: {}, stream: null, src: null, chans: 2, subs: [] };

/* Buffer modes → AudioContext latencyHint. MIN asks for the smallest buffer the device allows. */
E.BUF = {
  min:  { label: 'MIN',  hint: 0,             title: 'Smallest buffer the device allows. Lowest latency; may crackle on busy machines' },
  low:  { label: 'LOW',  hint: 'interactive', title: 'Browser default for live audio' },
  safe: { label: 'SAFE', hint: 'balanced',    title: 'Larger buffer. Use if MIN/LOW crackle' },
};

/* Output safety: zero-latency stereo peak limiter (instant attack, smooth release). */
GX.worklets.push(function () {
  class Limiter extends AudioWorkletProcessor {
    constructor() { super(); this.g = 1; this.gr = 1; this.n = 0; }
    process([inp], [out]) {
      if (!inp.length) { for (const o of out) o.fill(0); return true; }
      const ceil = .944, rel = 1 - Math.exp(-1 / (sampleRate * .08)), L = inp[0], R = inp[1] || inp[0], oL = out[0], oR = out[1] || out[0];
      let g = this.g, min = 1;
      for (let i = 0; i < L.length; i++) {
        const a = Math.max(Math.abs(L[i]), Math.abs(R[i])), t = a > ceil ? ceil / a : 1;
        g += (1 - g) * rel;
        if (t < g) g = t;
        if (g < min) min = g;
        oL[i] = L[i] * g; oR[i] = R[i] * g;
      }
      this.g = g; this.gr = Math.min(this.gr, min);
      if ((++this.n & 7) === 0) { this.port.postMessage(this.gr); this.gr = 1; }
      return true;
    }
  }
  registerProcessor('gx-limit', Limiter);
});

/* Helpers handed to every module's create(). on() subscriptions are dropped automatically on teardown. */
const helpers = c => ({
  ctx: c,
  gain: (v = 1) => { const n = c.createGain(); n.gain.value = v; return n; },
  bq: (type, f, Q, g) => {
    const n = c.createBiquadFilter(); n.type = type; n.frequency.value = f;
    if (Q !== undefined) n.Q.value = Q; if (g !== undefined) n.gain.value = g;
    return n;
  },
  shaper: (curve, os = 'none') => { const n = c.createWaveShaper(); n.curve = curve; n.oversample = os; return n; },
  worklet: (name, opt) => new AudioWorkletNode(c, name, opt),
  glide: (p, v, tc = .015) => { if (isFinite(v)) p.setTargetAtTime(v, c.currentTime, tc); },
  analyser: size => { const a = c.createAnalyser(); a.fftSize = size; a.smoothingTimeConstant = 0; return a; },
  on: (type, fn) => { E.subs.push(GX.on(type, fn)); },
});

async function loadWorklets(c) {
  const src = GX.worklets.map(f => `(${f.toString()})();`).join('\n');
  const url = URL.createObjectURL(new Blob([src], { type: 'text/javascript' }));
  try { await c.audioWorklet.addModule(url); }
  catch { await c.audioWorklet.addModule('data:text/javascript;charset=utf-8,' + encodeURIComponent(src)); }
  finally { URL.revokeObjectURL(url); }
}

const sinkOf = id => !id || id === 'default' ? '' : id;

/* opts: { buf: 'min' | 'low' | 'safe', sinkId } */
E.build = async (opts = {}) => {
  const AC = window.AudioContext || window.webkitAudioContext;
  const latencyHint = (E.BUF[opts.buf] || E.BUF.min).hint, sinkId = sinkOf(opts.sinkId);
  let c;
  try { c = new AC(sinkId ? { latencyHint, sinkId } : { latencyHint }); }
  catch { c = new AC({ latencyHint }); }
  E.ctx = c;
  if (sinkId && c.setSinkId && (c.sinkId || '') !== sinkId) { try { await c.setSinkId(sinkId); } catch (e) { console.warn(e); } }
  if (!c.audioWorklet) throw new Error('AudioWorklet unsupported');
  await loadWorklets(c);
  const h = E.h = helpers(c);

  // input stage: pick channel 1, 2 or both, fold to mono
  E.split = c.createChannelSplitter(2);
  E.chG = [h.gain(1), h.gain(0)];
  E.mono = h.gain(1); E.mono.channelCount = 1; E.mono.channelCountMode = 'explicit';
  E.chAn = [0, 1].map(i => { const a = h.analyser(256); E.split.connect(a, i); E.split.connect(E.chG[i], i); E.chG[i].connect(E.mono); return a; });

  // output stage
  E.limiter = h.worklet('gx-limit', { outputChannelCount: [2] });
  E.limiter.port.onmessage = e => { E.gr = e.data; };
  E.mute = h.gain(1); E.pwr = h.gain(0);
  E.limiter.connect(E.mute).connect(E.pwr).connect(c.destination);
  E.aux = h.gain(1); E.aux.connect(E.limiter);

  // taps (pre-mute, so meters and tuner keep working while muted)
  E.taps.in = h.analyser(4096);
  E.taps.out = h.analyser(2048);
  E.taps.L = h.analyser(1024); E.taps.R = h.analyser(1024);
  const sp = c.createChannelSplitter(2);
  E.limiter.connect(E.taps.out); E.limiter.connect(sp);
  sp.connect(E.taps.L, 0); sp.connect(E.taps.R, 1);

  // modules
  const api = Object.assign({ taps: E.taps, aux: E.aux }, h);
  for (const m of GX.mods) if (m.create) E.inst[m.id] = m.create(api) || {};

  // chain: in → fx… → out → limiter
  const chain = GX.mods.filter(m => m.kind !== 'panel').sort((a, b) => a.order - b.order);
  let prev = E.mono;
  for (const m of chain) {
    const inst = E.inst[m.id];
    if (!inst || !inst.input) continue;
    if (m.kind === 'fx') {
      const s = E.slots[m.id] = { in: h.gain(1), out: h.gain(1), dry: h.gain(0), wet: h.gain(1), inst, on: true };
      s.in.connect(inst.input); inst.output.connect(s.wet).connect(s.out);
      s.in.connect(s.dry).connect(s.out);
      prev.connect(s.in); prev = s.out;
    } else {
      prev.connect(inst.input); prev = inst.output;
      if (m.kind === 'in') inst.output.connect(E.taps.in);
    }
  }
  prev.connect(E.limiter);
};

/* Close the context and drop all module instances and subscriptions. The input stream is kept. */
E.teardown = async () => {
  for (const off of E.subs) off();
  E.subs = [];
  if (E.src) { try { E.src.disconnect(); } catch {} }
  const c = E.ctx;
  E.ctx = null; E.src = null; E.inst = {}; E.slots = {}; E.gr = 1;
  if (c) { try { await c.close(); } catch {} }
};

E.set = (id, v, key) => { const i = E.inst[id]; if (i && i.set) i.set(v, key); };

E.enable = (id, on) => {
  const s = E.slots[id];
  if (!s) return;
  s.on = on;
  if (s.inst.enable) { s.inst.enable(on); return; }
  E.h.glide(s.wet.gain, on ? 1 : 0, .006);
  E.h.glide(s.dry.gain, on ? 0 : 1, .006);
};

E.setSource = stream => {
  if (E.src) { try { E.src.disconnect(); } catch {} }
  if (E.stream && E.stream !== stream) for (const t of E.stream.getTracks()) t.stop();
  E.stream = stream; E.src = null; E.chans = 2; E.inRate = 0;
  if (!stream) return;
  const tr = stream.getAudioTracks()[0], st = tr && tr.getSettings ? tr.getSettings() : {};
  if (st.channelCount) E.chans = st.channelCount;
  if (st.sampleRate) E.inRate = st.sampleRate;
  if (!E.ctx) return;
  E.src = E.ctx.createMediaStreamSource(stream);
  E.src.connect(E.split);
};

E.setChannel = ch => {
  if (!E.ctx) return;
  if (E.chans < 2) ch = '1';
  const [a, b] = ch === '2' ? [0, 1] : ch === '12' ? [.5, .5] : [1, 0];
  E.h.glide(E.chG[0].gain, a, .01); E.h.glide(E.chG[1].gain, b, .01);
};

E.power = on => { if (E.ctx) E.h.glide(E.pwr.gain, on ? 1 : 0, .02); };
E.setMute = on => { if (E.ctx) E.h.glide(E.mute.gain, on ? 0 : 1, .008); };

/* Is the running context already on this output device? */
E.onSink = id => !E.ctx || !E.ctx.setSinkId || (E.ctx.sinkId || '') === sinkOf(id);

/* Latency estimate in seconds. out = render buffer + device output; in = what the input track reports
   (the browser's internal capture buffering is not reported, so the real figure is somewhat higher);
   fx = sum of `latency` declared by enabled modules. */
E.latency = () => {
  const c = E.ctx, r = { out: 0, in: 0, fx: 0, total: 0 };
  if (!c) return r;
  r.out = (c.baseLatency || 0) + (c.outputLatency || 0);
  const tr = E.stream && E.stream.getAudioTracks()[0], st = tr && tr.getSettings ? tr.getSettings() : null;
  if (st && st.latency) r.in = st.latency;
  for (const id in E.slots) { const s = E.slots[id]; if (s.on && s.inst.latency) r.fx += s.inst.latency; }
  r.total = r.out + r.in + r.fx;
  return r;
};

E.now = () => E.ctx ? E.ctx.currentTime : 0;
E.db = db;
})();
