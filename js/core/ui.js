/* GX-01 · UI components (knob, cells, buttons, meters) and canvas drawing helpers. */
(() => {
'use strict';
const { clamp, todb } = GX.util;
const UI = GX.ui = {};

const el = (tag, cls, html) => { const e = document.createElement(tag); if (cls) e.className = cls; if (html) e.innerHTML = html; return e; };
UI.el = el;

/* ---------- knob ----------
   p: param def; get(): current value; set(v): commit new value.
   Drag vertically (Shift = fine), wheel, arrow keys, double-click resets. */
const R = 18;
const pt = a => { const r = a * Math.PI / 180; return (20 + R * Math.sin(r)).toFixed(2) + ' ' + (20 - R * Math.cos(r)).toFixed(2); };
const arc = (a0, a1) => a1 - a0 < .5 ? '' : `M${pt(a0)}A${R} ${R} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${pt(a1)}`;
const TRACK = arc(-135, 135);

UI.knob = (p, get, set) => {
  const k = el('div', 'knob');
  k.tabIndex = 0;
  k.setAttribute('role', 'slider');
  k.setAttribute('aria-valuemin', 0); k.setAttribute('aria-valuemax', 100);
  k.innerHTML = `<span class="l"></span><svg viewBox="0 0 40 40" aria-hidden="true"><path class="trk" d="${TRACK}"/><path class="val"/>` +
    `<circle class="face" cx="20" cy="20" r="13"/><line class="ptr" x1="20" y1="15" x2="20" y2="9"/></svg><span class="v"></span>`;
  const lab = k.querySelector('.l'), val = k.querySelector('.val'), ptr = k.querySelector('.ptr'), out = k.querySelector('.v');
  const a0 = p.bi ? -135 + 270 * GX.toN(p, 0) : -135;
  const stepN = p.step ? GX.toN(p, p.min + p.step) : 0;   // normalised size of one step

  let drag = null;
  k.addEventListener('pointerdown', e => {
    if (e.button) return;
    e.preventDefault(); k.focus();
    k.setPointerCapture(e.pointerId);
    drag = { y: e.clientY, n: GX.toN(p, get()) }; k.classList.add('drag');
  });
  k.addEventListener('pointermove', e => {
    if (!drag) return;
    drag.n = clamp(drag.n + (drag.y - e.clientY) / (e.shiftKey ? 900 : 180), 0, 1);
    drag.y = e.clientY;
    set(GX.fromN(p, drag.n));
  });
  const end = () => { drag = null; k.classList.remove('drag'); };
  k.addEventListener('pointerup', end);
  k.addEventListener('pointercancel', end);
  k.addEventListener('dblclick', () => set(p.def));
  const nudge = dir => set(p.step && stepN >= .004 ? get() + dir * p.step : GX.fromN(p, GX.toN(p, get()) + dir * .02));
  k.addEventListener('wheel', e => {
    if (document.activeElement !== k) return;   // only a clicked/focused knob takes the wheel; otherwise the page scrolls
    e.preventDefault();
    const dir = -Math.sign(e.deltaY || e.deltaX);
    if (e.shiftKey && !(p.step && stepN >= .004)) set(GX.fromN(p, GX.toN(p, get()) + dir * .004)); else nudge(dir);
  }, { passive: false });
  k.addEventListener('keydown', e => {
    const dir = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[e.key];
    const n = GX.toN(p, get());
    let to;
    if (dir) to = p.step && !e.shiftKey ? GX.fit(p, get() + dir * p.step) : GX.fromN(p, n + dir * (e.shiftKey ? .004 : .02));
    else to = { PageUp: GX.fromN(p, n + .1), PageDown: GX.fromN(p, n - .1), Home: p.min, End: p.max }[e.key];
    if (to === undefined) return;
    e.preventDefault(); e.stopPropagation();
    set(to);
  });

  k.draw = all => {
    const v = all[p.key], a = -135 + 270 * GX.toN(p, v);
    const name = p.lab ? p.lab(all) : p.l;
    if (lab.textContent !== name) { lab.textContent = name; k.setAttribute('aria-label', name); }
    val.setAttribute('d', p.bi ? (a < a0 ? arc(a, a0) : arc(a0, a)) : arc(-135, a));
    ptr.setAttribute('transform', `rotate(${a.toFixed(2)} 20 20)`);
    const txt = GX.show(p, v, all);
    out.textContent = txt;
    k.setAttribute('aria-valuenow', Math.round(GX.toN(p, v) * 100));
    k.setAttribute('aria-valuetext', txt);
    k.classList.toggle('dim', !!(p.dim && p.dim(all)));
  };
  return k;
};

/* ---------- cells: label / body / value columns that sit beside knobs ---------- */
UI.cell = (label, body, value = '', wide = false) => {
  const c = el('div', 'cell' + (wide ? ' w2' : ''));
  c.append(el('span', 'l', label));
  const box = el('div', 'box'); if (body) box.append(body); c.append(box);
  const v = el('span', 'v', value); c.append(v);
  c.val = v;
  return c;
};
const ICON = {
  dot: '<svg viewBox="0 0 10 10"><rect x="1" y="1" width="8" height="8" rx="1"/></svg>',
  play: '<svg viewBox="0 0 10 10"><path d="M2 1l7 4-7 4z"/></svg>',
  stop: '<svg viewBox="0 0 10 10"><rect x="1.5" y="1.5" width="7" height="7" rx=".5"/></svg>',
  mute: '<svg viewBox="0 0 10 10"><path d="M1 3.5h2l3-2.5v8L3 6.5H1z"/></svg>',
};
UI.icon = name => ICON[name];
UI.button = (aria, icon, onClick) => {
  const b = el('button', 'sq', ICON[icon] || icon);
  b.type = 'button';
  b.setAttribute('aria-label', aria); b.title = aria;
  b.addEventListener('click', onClick);
  return b;
};
UI.led = () => el('span', 'led');

/* Horizontal level meter (one or more rows). zone: [lo, hi] dBFS shaded target band. */
UI.meter = (rows, { floor = -60, zone = null, hot = -6 } = {}) => {
  const wrap = el('div');
  const map = d => clamp((d - floor) / -floor, 0, 1);
  const bars = rows.map(name => {
    const r = el('div', 'mtr', `<span>${name}</span>`), bar = el('div', 'bar'), fill = el('i'), peak = el('b');
    bar.style.setProperty('--hot', map(hot) * 100 + '%');
    if (zone) { const u = el('u'); u.style.left = map(zone[0]) * 100 + '%'; u.style.width = (map(zone[1]) - map(zone[0])) * 100 + '%'; bar.append(u); }
    bar.append(fill, peak); r.append(bar); wrap.append(r);
    return { fill, peak, pk: 0, pkT: 0 };
  });
  // set(i, linear peak) — falls back smoothly, holds a peak marker for 1.2 s
  wrap.set = (i, lin) => {
    const b = bars[i], n = map(todb(lin)), now = performance.now();
    b.fill.style.clipPath = `inset(0 ${(100 - n * 100).toFixed(1)}% 0 0)`;
    if (n >= b.pk || now - b.pkT > 1200) { b.pk = n; b.pkT = now; }
    b.peak.style.left = `calc(${(b.pk * 100).toFixed(1)}% - 1px)`;
    b.peak.style.opacity = b.pk > .01 ? 1 : 0;
  };
  return wrap;
};

/* Peak follower for analysers: returns the decayed peak (linear). */
const tmp = new Float32Array(4096);
UI.peak = (an, prev, fall = .9) => {
  let p = 0;
  if (an) {
    const n = Math.min(an.fftSize, tmp.length), b = n === tmp.length ? tmp : tmp.subarray(0, n);
    an.getFloatTimeDomainData(b);
    for (let i = 0; i < n; i++) { const a = b[i] < 0 ? -b[i] : b[i]; if (a > p) p = a; }
  }
  return Math.max(p, prev * fall);
};

/* ---------- canvas helpers ---------- */
UI.C = {};
UI.readColors = () => {
  const s = getComputedStyle(document.documentElement);
  for (const k of ['ink', 'ink2', 'line', 'line2', 'track', 'accent', 'panel', 'lcd', 'lcd2', 'lcd3', 'lcdink', 'lcdink2']) UI.C[k] = s.getPropertyValue('--' + k).trim();
};
UI.dpr = () => Math.min(2, window.devicePixelRatio || 1);
UI.fit = cv => {
  const d = UI.dpr(), r = cv.getBoundingClientRect();
  cv.width = Math.max(1, Math.round(r.width * d)); cv.height = Math.max(1, Math.round(r.height * d));
};

/* Magnitude response (dB) of a cascade of biquads described as { type, f, Q, g }.
   Uses offline BiquadFilterNodes so the picture matches Web Audio exactly. */
let oc = null;
const pool = [];
UI.response = (specs, freqs) => {
  const n = freqs.length, sum = new Float32Array(n);
  try {
    oc = oc || new OfflineAudioContext(1, 128, 48000);
    const mag = new Float32Array(n), ph = new Float32Array(n);
    specs.forEach((s, i) => {
      const b = pool[i] = pool[i] || oc.createBiquadFilter();
      b.type = s.type; b.frequency.value = s.f; b.Q.value = s.Q === undefined ? 1 : s.Q; b.gain.value = s.g || 0;
      b.getFrequencyResponse(freqs, mag, ph);
      for (let j = 0; j < n; j++) sum[j] += todb(mag[j]);
    });
  } catch {}
  return sum;
};
const logFreqs = n => { const f = new Float32Array(n); for (let i = 0; i < n; i++) f[i] = 20 * Math.pow(1000, i / (n - 1)); return f; };
let freqCache = null;
UI.freqs = W => (freqCache && freqCache.length === W ? freqCache : (freqCache = logFreqs(W)));

/* Frequency-response plot: x = 20 Hz..20 kHz (log), y = ±range dB around a dotted 0 dB line. */
UI.plotResp = (g, W, H, sumDb, range = 15, marks = true) => {
  const C = UI.C, d = UI.dpr(), mid = Math.round(H / 2), n = sumDb.length;
  g.fillStyle = C.line2;
  for (let x = 0; x < W; x += 4 * d) g.fillRect(x, mid, 2 * d, d);
  if (marks) for (const f of [100, 1000, 10000]) g.fillRect(Math.round(W * Math.log10(f / 20) / 3), H - 3 * d, d, 3 * d);
  const X = i => i * W / (n - 1), Y = v => mid - clamp(v / range, -1, 1) * (mid - 2 * d);
  g.beginPath(); g.moveTo(0, mid);
  for (let i = 0; i < n; i++) g.lineTo(X(i), Y(sumDb[i]));
  g.lineTo(W, mid); g.closePath();
  g.globalAlpha = .18; g.fillStyle = C.accent; g.fill(); g.globalAlpha = 1;
  g.beginPath();
  for (let i = 0; i < n; i++) i ? g.lineTo(X(i), Y(sumDb[i])) : g.moveTo(X(i), Y(sumDb[i]));
  g.strokeStyle = C.ink; g.lineWidth = 1.25 * d; g.lineJoin = 'round'; g.stroke();
};
UI.baseline = (g, W, H) => { const d = UI.dpr(); g.fillStyle = UI.C.line2; g.fillRect(0, H - d, W, d); };
})();
