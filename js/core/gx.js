/* GX-01 · core: namespace, math, parameter model, formatting, events, module registry, storage.
   Loaded first. Everything else hangs off window.GX. */
(() => {
'use strict';

const GX = window.GX = {
  mods: [],       // registered module definitions (see GX.module)
  worklets: [],   // AudioWorkletProcessor sources, bundled into one blob at power-on
};

/* ---------- math ---------- */
const clamp = (x, a, b) => x < a ? a : x > b ? b : x;
const db = x => Math.pow(10, x / 20);
const todb = x => 20 * Math.log10(x > 1e-9 ? x : 1e-9);
const pad = (n, w = 2) => String(n).padStart(w, '0');
GX.util = { clamp, db, todb, pad, $: s => document.querySelector(s) };

/* ---------- events ---------- */
const handlers = {};
GX.on = (type, fn) => {   // returns an unsubscribe function
  (handlers[type] = handlers[type] || []).push(fn);
  return () => { const a = handlers[type], i = a.indexOf(fn); if (i >= 0) a.splice(i, 1); };
};
GX.emit = (type, ...args) => { for (const fn of handlers[type] || []) fn(...args); };

/* ---------- value formatting (by unit) ---------- */
const sgn = v => v > .0499 ? '+' : v < -.0499 ? '−' : '';
const F = GX.fmt = {
  dB: v => sgn(v) + Math.abs(v).toFixed(Math.abs(v) < 10 ? 1 : 0) + 'dB',
  ms: v => v < 10 ? v.toFixed(1) + 'ms' : v < 1000 ? Math.round(v) + 'ms' : (v / 1000).toFixed(2) + 's',
  s: v => v.toFixed(1) + 's',
  Hz: v => v < 1 ? v.toFixed(2) + 'Hz' : v < 10 ? v.toFixed(1) + 'Hz' : v < 1000 ? Math.round(v) + 'Hz' : (v / 1000).toFixed(v < 10000 ? 1 : 0) + 'k',
  '%': v => Math.round(v * 100) + '%',
  '±%': v => sgn(v) + Math.round(Math.abs(v) * 100) + '%',
  ':1': v => v.toFixed(v < 10 ? 1 : 0) + ':1',
  Q: v => 'Q' + v.toFixed(1),
  bpm: v => String(Math.round(v)),
  '': v => String(Math.round(v * 100) / 100),
};

/* ---------- parameter model ----------
   A param is described in real units and the knob works in a normalised 0..1 space:
     { l: 'Label', min, max, def, unit: 'dB'|'ms'|'Hz'|'%'|..., scale: 'lin'|'log', step,
       opts: ['A','B'],           // stepped choice; value is the index
       f: (v, all) => string,     // custom formatter
       lab: all => string,        // label that depends on other params
       dim: all => bool }         // greyed out when irrelevant                                     */
GX.param = (key, d) => {
  const p = Object.assign({ key, l: key, scale: 'lin', unit: '' }, d);
  if (p.opts) { p.min = 0; p.max = p.opts.length - 1; p.step = 1; }
  if (p.def === undefined) p.def = p.min;
  p.bi = p.scale === 'lin' && p.min < 0 && p.max > 0;
  return p;
};
GX.toN = (p, v) => clamp(p.scale === 'log' ? Math.log(v / p.min) / Math.log(p.max / p.min) : (v - p.min) / (p.max - p.min), 0, 1);
GX.fit = (p, v) => {
  v = +v;
  if (!isFinite(v)) return p.def;
  if (p.step) v = p.min + Math.round((v - p.min) / p.step) * p.step;
  return clamp(v, p.min, p.max);
};
GX.fromN = (p, n) => {
  n = clamp(n, 0, 1);
  return GX.fit(p, p.scale === 'log' ? p.min * Math.pow(p.max / p.min, n) : p.min + n * (p.max - p.min));
};
GX.show = (p, v, all) => p.f ? p.f(v, all) : p.opts ? p.opts[v] : (F[p.unit] || F[''])(v);

/* ---------- module registry ----------
   Every panel on the unit is a module. See README.md for the full contract. Summary:
     id, name, tag (2-3 letter chain label), order (position, low → high),
     kind: 'in' | 'fx' | 'out' | 'panel',
     params: { key: paramDef }, presets: [{ name, v: { key: value } }], on (default enabled, fx only),
     worklet: function () { ...registerProcessor(...) }   // optional, must be self-contained
     create(api) → { input, output, set(v, key), enable(on)?, ... }   // audio, built at power-on
     change(v, key)        // non-audio side effects, runs even while powered off
     cells(ui, ctl) → [el] // extra controls placed after the knobs
     tick(rt)              // per animation frame (meters, LEDs)
     vis: { live, draw(g, W, H, rt) }                                                              */
GX.module = def => {
  const m = Object.assign({ order: 50, kind: 'fx', presets: [], params: {}, on: false }, def);
  m.P = Object.entries(m.params).map(([k, d]) => GX.param(k, d));
  m.byKey = Object.fromEntries(m.P.map(p => [p.key, p]));
  m.defaults = () => Object.fromEntries(m.P.map(p => [p.key, p.def]));
  if (m.worklet) GX.worklets.push(m.worklet);
  GX.mods.push(m);
  return m;
};

/* ---------- storage ---------- */
const KEY = 'gx01.v1';
let saveT = 0;
GX.store = {
  load() { try { return JSON.parse(localStorage.getItem(KEY) || 'null'); } catch { return null; } },
  save(s) { clearTimeout(saveT); saveT = setTimeout(() => { try { localStorage.setItem(KEY, JSON.stringify(s)); } catch {} }, 300); },
};
})();
