/* GX-01 · frame: builds the unit from the registered modules and owns state, presets, patches,
   devices, power, keyboard, the display and the render loop. Modules never touch each other;
   they talk to the frame through GX.app and to shared services through GX.on / GX.transport. */
(() => {
'use strict';
const { $, todb, pad } = GX.util;
const E = GX.engine, D = GX.devices, T = GX.transport, UI = GX.ui;

const mods = GX.mods.slice().sort((a, b) => a.order - b.order);
const byId = Object.fromEntries(mods.map(m => [m.id, m]));
const fx = mods.filter(m => m.kind === 'fx');
const chain = mods.filter(m => m.kind !== 'panel');

/* ---------- state (persisted) ---------- */
const saved = GX.store.load() || {};
const S = {
  patch: typeof saved.patch === 'string' ? saved.patch : null,
  io: Object.assign({ in: null, out: null, ch: '1', buf: 'min' }, saved.io),
  seen: Object.assign({ in: {}, out: {} }, saved.seen),
  mods: {},
};
for (const m of mods) {
  const sv = (saved.mods || {})[m.id] || {}, v = m.defaults();
  if (sv.v) for (const p of m.P) if (p.key in sv.v) v[p.key] = GX.fit(p, sv.v[p.key]);
  S.mods[m.id] = { on: m.kind === 'fx' ? (typeof sv.on === 'boolean' ? sv.on : m.on) : true, preset: sv.preset || null, v };
}
const save = () => GX.store.save(S);
let powered = false, muted = false, busy = null;

/* ---------- status line ---------- */
let statusMsg = '', noteMsg = '', noteT = 0;
const status = s => { statusMsg = s || ''; };
const note = (s, ms = 2500) => { noteMsg = s; noteT = performance.now() + ms; };

/* ---------- module cards ---------- */
const cards = {};
const rtOf = (m, now = performance.now()) => ({
  m, v: S.mods[m.id].v, inst: E.inst[m.id], E, live: powered && !!E.ctx, on: S.mods[m.id].on, C: UI.C, d: UI.dpr(), now,
});
const drawVis = (m, rt = rtOf(m)) => { const cv = cards[m.id].vis; m.vis.draw.call(m, cv.getContext('2d'), cv.width, cv.height, rt); };

mods.forEach((m, i) => {
  const card = UI.el('section', 'mod'), c = cards[m.id] = { el: card, knobs: [] };
  card.setAttribute('aria-label', m.name);
  const h = UI.el('h2', '', `<em>${pad(i)}</em><span class="name">${m.name}</span><span class="sp"></span>`);
  if (m.presets.length) {
    const lab = UI.el('label', 'sel pre'), sel = UI.el('select');
    sel.setAttribute('aria-label', m.name + ' preset');
    const custom = new Option('Custom', ''); custom.hidden = custom.disabled = true;
    sel.append(custom, ...m.presets.map(p => new Option(p.name, p.name)));
    sel.onchange = () => applyPreset(m.id, sel.value, true);
    lab.append(sel); h.append(lab); c.pre = sel;
  }
  if (m.kind === 'fx') {
    const n = fx.indexOf(m) + 1, b = UI.el('button', 'byp', '<i></i>');
    b.type = 'button';
    b.setAttribute('aria-label', m.name + ' on/off');
    b.title = `${m.name} on/off` + (n <= 10 ? ` (${n % 10})` : '');
    b.onclick = () => setEnabled(m.id, !S.mods[m.id].on, true);
    h.append(b); c.byp = b;
  }
  card.append(h);
  if (m.vis) { c.vis = UI.el('canvas', 'vis'); c.vis.setAttribute('aria-hidden', 'true'); card.append(c.vis); }
  const row = UI.el('div', 'knobs');
  for (const p of m.P) {
    const k = UI.knob(p, () => S.mods[m.id].v[p.key], val => setParam(m.id, p.key, val));
    row.append(k); c.knobs.push(k);
  }
  if (m.cells) for (const el of m.cells(UI) || []) row.append(el);
  card.append(row);
  $('#mods').append(card);
});

function paint(id) {
  const m = byId[id], c = cards[id], st = S.mods[id];
  for (const k of c.knobs) k.draw(st.v);
  c.el.classList.toggle('off', m.kind === 'fx' && !st.on);
  if (c.byp) c.byp.setAttribute('aria-pressed', st.on);
  if (c.pre) c.pre.value = st.preset || '';
  if (m.vis && !(m.vis.live && powered)) drawVis(m);
}

/* ---------- parameters, presets, bypass, patches ---------- */
const presetValues = (m, pr) => { const v = m.defaults(); for (const k in pr.v) if (m.byKey[k]) v[k] = GX.fit(m.byKey[k], pr.v[k]); return v; };
const same = (a, b) => Math.abs(a - b) <= 1e-6 * Math.max(1, Math.abs(a));
const matchPreset = m => {
  const v = S.mods[m.id].v;
  const pr = m.presets.find(pr => { const pv = presetValues(m, pr); return m.P.every(p => same(pv[p.key], v[p.key])); });
  return pr ? pr.name : null;
};
function commit(m, key) {
  const v = S.mods[m.id].v;
  if (m.change) m.change(v, key);
  if (E.ctx) E.set(m.id, v, key);
  paint(m.id);
  save();
}
function setParam(id, key, val) {
  const m = byId[id], st = S.mods[id], p = m.byKey[key];
  if (!p) return;
  val = GX.fit(p, val);
  if (st.v[key] === val) return;
  st.v[key] = val;
  st.preset = matchPreset(m);
  if (m.kind === 'fx') dirtyPatch();
  commit(m, key);
}
function applyPreset(id, name, user) {
  const m = byId[id], pr = m.presets.find(p => p.name === name);
  if (!pr) return;
  Object.assign(S.mods[id].v, presetValues(m, pr));
  S.mods[id].preset = name;
  commit(m);
  if (user && m.kind === 'fx') { if (!S.mods[id].on) setEnabled(id, true); dirtyPatch(); }
}
function setEnabled(id, on, user) {
  const st = S.mods[id];
  st.on = on;
  if (E.ctx) E.enable(id, on);
  paint(id); drawChain();
  if (user) dirtyPatch();
  save();
}
function applyPatch(name) {
  const pt = GX.patches.find(p => p.name === name);
  if (!pt) return;
  for (const m of fx) {
    const e = pt.fx[m.id];
    if (!e) { setEnabled(m.id, false); continue; }
    const [pn, over] = Array.isArray(e) ? e : [e, null];
    applyPreset(m.id, pn);
    if (over) {
      for (const k in over) if (m.byKey[k]) S.mods[m.id].v[k] = GX.fit(m.byKey[k], over[k]);
      S.mods[m.id].preset = matchPreset(m);
      commit(m);
    }
    setEnabled(m.id, true);
  }
  S.patch = name; drawPatch(); save();
}
function dirtyPatch() { if (S.patch !== null) { S.patch = null; drawPatch(); } }

const patchSel = $('#patch');
{
  const custom = new Option('Custom', ''); custom.hidden = custom.disabled = true;
  patchSel.append(custom, ...GX.patches.map(p => new Option(p.name, p.name)));
  patchSel.onchange = () => applyPatch(patchSel.value);
}
function drawPatch() { patchSel.value = S.patch || ''; }

/* ---------- signal chain strip (LCD) ---------- */
const chainEl = $('#chain'), chainBtns = {};
chain.forEach((m, i) => {
  if (i) chainEl.append(UI.el('span', '', '›'));
  const b = UI.el('button', '', m.tag);
  b.type = 'button';
  if (m.kind === 'fx') { b.title = m.name + ' on/off'; b.onclick = () => setEnabled(m.id, !S.mods[m.id].on, true); }
  else b.disabled = true;
  chainEl.append(b); chainBtns[m.id] = b;
});
function drawChain() { for (const m of chain) chainBtns[m.id].classList.toggle('on', S.mods[m.id].on); }

/* ---------- devices ---------- */
const inSel = $('#inDev'), outSel = $('#outDev');
function fill(sel, k) {
  const list = D.list[k];
  if (!D.supported) { sel.replaceChildren(new Option('Unsupported', '')); sel.disabled = true; return; }
  if (!list.some(d => d.label)) { sel.replaceChildren(new Option(powered ? 'No access' : 'Press PWR', '')); sel.disabled = true; return; }
  sel.replaceChildren(...list.map((d, i) => new Option(D.clean(d.label) || (k === 'in' ? 'Input ' : 'Output ') + (i + 1), d.deviceId)));
  sel.value = D.sel[k] || '';
  sel.disabled = k === 'out' && !D.canSink;
  const o = sel.options[sel.selectedIndex];
  sel.title = k === 'out' && !D.canSink ? 'Output selection needs Chrome or Edge 110+' : o ? o.text : '';
}
function drawDevices() { fill(inSel, 'in'); fill(outSel, 'out'); }
const labelOf = (k, id) => { const d = D.list[k].find(d => d.deviceId === id); return d ? D.clean(d.label) : ''; };

let openSeq = 0, chManual = false;
async function openInput() {
  if (!powered || !E.ctx) return;
  const seq = ++openSeq, id = D.sel.in || S.io.in || 'default';
  status('OPENING INPUT');
  try {
    const s = await D.open(id, E.ctx.sampleRate);
    if (seq !== openSeq || !powered) { for (const t of s.getTracks()) t.stop(); return; }
    E.setSource(s); E.inputId = id; E.srcT = performance.now(); chManual = false;
    E.setChannel(S.io.ch);
    const tr = s.getAudioTracks()[0];
    if (tr) tr.onended = () => { if (E.stream === s) status('INPUT LOST — RECONNECT OR PICK ANOTHER'); };
    status('');
    // a rate mismatch makes the browser resample the input, which adds buffering
    if (E.inRate && E.inRate !== E.ctx.sampleRate) note(`IN ${khz(E.inRate)} ≠ OUT ${khz(E.ctx.sampleRate)} KHZ — SET BOTH TO THE SAME RATE FOR LOWER LATENCY`, 7000);
  } catch (e) {
    if (seq !== openSeq) return;
    console.warn(e);
    E.setSource(null); E.inputId = null;
    status(e && e.name === 'NotAllowedError' ? 'MIC ACCESS BLOCKED — ALLOW IT IN THE ADDRESS BAR'
      : e && e.name === 'NotFoundError' ? 'NO INPUT DEVICE FOUND' : 'COULD NOT OPEN INPUT');
  }
  drawCh(); drawInfo();
}
async function refreshDevices() {
  const ch = await D.refresh();
  drawDevices(); save();
  if (ch.added.in) note('IN → ' + labelOf('in', D.sel.in));
  else if (ch.added.out) note('OUT → ' + labelOf('out', D.sel.out));
  if (!powered) return;
  if ((D.sel.in || 'default') !== E.inputId) await openInput();
  if (ch.out) await syncOutput();
}
inSel.onchange = () => { D.choose('in', inSel.value); save(); drawDevices(); openInput(); };
outSel.onchange = () => { D.choose('out', outSel.value); save(); drawDevices(); syncOutput(); };

// buffer mode: MIN / LOW / SAFE
const bufBtns = Object.entries(E.BUF).map(([key, b]) => {
  const el = UI.el('button', '', b.label);
  el.type = 'button'; el.dataset.v = key; el.title = b.title;
  el.setAttribute('role', 'radio');
  el.onclick = () => { if (S.io.buf === key) return; S.io.buf = key; drawBuf(); save(); syncOutput(); };
  $('#buf').append(el);
  return el;
});
function drawBuf() { for (const b of bufBtns) b.setAttribute('aria-checked', S.io.buf === b.dataset.v); }

// input channel picker: 1 / 2 / 1+2, with activity dots
const chBtns = [['1', '1'], ['2', '2'], ['12', '1+2']].map(([val, txt]) => {
  const b = UI.el('button', '', txt);
  b.type = 'button'; b.dataset.v = val;
  b.setAttribute('role', 'radio');
  b.setAttribute('aria-label', val === '12' ? 'Channels 1 and 2' : 'Channel ' + val);
  b.onclick = () => { S.io.ch = val; chManual = true; E.setChannel(val); drawCh(); save(); };
  $('#inCh').append(b);
  return b;
});
function drawCh() {
  const mono = powered && E.src && E.chans < 2;
  for (const b of chBtns) {
    b.disabled = !!mono && b.dataset.v !== '1';
    b.setAttribute('aria-checked', (mono ? '1' : S.io.ch) === b.dataset.v);
  }
}
const khz = r => (r / 1000).toFixed(1);
const ms = s => (s * 1000).toFixed(1);
function drawInfo() {
  const c = E.ctx;
  if (!c) { $('#sr').textContent = '— KHZ'; return; }
  const L = E.latency(), rate = (E.inRate && E.inRate !== c.sampleRate ? khz(E.inRate) + '→' : '') + khz(c.sampleRate) + ' KHZ';
  const split = ` (${ms(c.baseLatency || 0)} BUF + ${ms(c.outputLatency || 0)} DEV)`;
  $('#sr').textContent = `${E.BUF[S.io.buf].label} · OUT ${ms(L.out)}${split}` + (L.in ? ` + IN ${ms(L.in)}` : '') + (L.fx ? ` + FX ${ms(L.fx)}` : '') + ` MS · ${rate}`;
}

/* ---------- engine lifecycle ---------- */
async function buildEngine() {
  status('STARTING');
  await E.build({ buf: S.io.buf, sinkId: D.canSink ? D.sel.out || S.io.out : null });
  E.bufMode = S.io.buf;
  for (const m of mods) E.set(m.id, S.mods[m.id].v);
  for (const m of fx) E.enable(m.id, S.mods[m.id].on);
  if (E.stream) E.setSource(E.stream);   // re-attach the open guitar input after a rebuild
  E.setChannel(S.io.ch);
  E.setMute(muted);
  status('');
}
/* The output device and buffer size are fixed when a context is created, so changing either rebuilds
   it: a short gap, the guitar input stays open, the metronome carries on. */
let syncing = null;
const outputStale = () => E.ctx && (!E.onSink(D.sel.out || S.io.out) || E.bufMode !== S.io.buf);
async function syncOutput() {
  if (syncing) { await syncing; if (!outputStale()) return; }
  if (!outputStale()) return;
  syncing = (async () => {
    for (let tries = 0; tries < 2 && outputStale(); tries++) {
      const playing = T.playing;
      T.stop();
      if (powered) { E.power(false); await new Promise(r => setTimeout(r, 30)); }
      await E.teardown();
      if (!powered) break;                 // next power-on builds with the new settings
      try { await buildEngine(); await E.ctx.resume(); E.power(true); }
      catch (e) { console.error(e); status('AUDIO INIT FAILED'); break; }
      if (playing) T.start(E.ctx);
    }
    if (outputStale()) note('OUTPUT DEVICE UNAVAILABLE');
    drawInfo();
  })();
  await syncing;
  syncing = null;
}

/* ---------- power & mute ---------- */
const pwrBtn = $('#pwr');
async function power(on) {
  if (busy) await busy;
  if (on === powered) return powered;
  if (!on) {
    powered = false;
    T.stop();
    E.power(false);
    pwrBtn.setAttribute('aria-pressed', false);
    openSeq++;
    setTimeout(() => { if (!powered && E.ctx) { E.setSource(null); E.inputId = null; E.ctx.suspend(); drawCh(); drawInfo(); } }, 150);
    status(''); tail = 40;
    return false;
  }
  busy = (async () => {
    try {
      if (!E.ctx) await buildEngine();
      await E.ctx.resume();
    } catch (e) {
      console.error(e);
      status('AUDIO INIT FAILED — USE CHROME OR EDGE');
      return false;
    }
    powered = true;
    pwrBtn.setAttribute('aria-pressed', true);
    E.setMute(muted); E.power(true);
    drawInfo();
    if (!raf) loop();
    await openInput();          // first open also triggers the permission prompt
    await refreshDevices();     // labels are visible now → auto-select interface / newest device
    await syncOutput();
    return true;
  })();
  const r = await busy;
  busy = null;
  return r;
}
pwrBtn.onclick = () => power(!powered);
function setMute(on) { muted = on; E.setMute(on); if (!raf) idle(); }

GX.app = { setParam, power, setMute, muted: () => muted, powered: () => powered, note, state: S };

/* ---------- keyboard ---------- */
addEventListener('keydown', e => {
  if (e.ctrlKey || e.metaKey || e.altKey || e.repeat) return;
  const tag = e.target && e.target.tagName;
  if (tag === 'SELECT' || tag === 'INPUT' || tag === 'TEXTAREA') return;
  const dg = /^Digit(\d)$/.exec(e.code);
  if (dg) {
    const m = fx[(+dg[1] + 9) % 10];
    if (m) { e.preventDefault(); setEnabled(m.id, !S.mods[m.id].on, true); }
    return;
  }
  for (const m of mods) if (m.keys && m.keys[e.code]) { e.preventDefault(); m.keys[e.code](); return; }
});

/* ---------- display ---------- */
const scope = $('#scope'), msgEl = $('#msg');
const ro = { in: $('#roIn'), note: $('#roNote'), lat: $('#roLat'), bpm: $('#roBpm'), sig: $('#roSig'), dots: $('#roDots') }, roLast = {};
const setRo = (k, s, cls) => { if (roLast[k] !== s) { roLast[k] = s; ro[k].textContent = s; } if (cls !== undefined) ro[k].classList.toggle('ok', cls); };
let dotsN = 0;
const outBuf = new Float32Array(2048), inBuf = new Float32Array(4096);

function drawScope() {
  const g = scope.getContext('2d'), W = scope.width, H = scope.height, d = UI.dpr(), C = UI.C;
  g.clearRect(0, 0, W, H);
  g.fillStyle = C.lcd2;
  for (let i = 1; i < 8; i++) g.fillRect(Math.round(W * i / 8), 0, d, H);
  for (let i = 1; i < 4; i++) g.fillRect(0, Math.round(H * i / 4), W, d);
  g.lineJoin = 'round';
  if (!(powered && E.ctx)) {
    g.strokeStyle = C.accent; g.globalAlpha = .35; g.lineWidth = 1.5 * d;
    g.beginPath(); g.moveTo(0, H / 2); g.lineTo(W, H / 2); g.stroke(); g.globalAlpha = 1;
    return;
  }
  const trace = (buf, n, color, width, gain) => {
    let s = 0;
    for (let i = 1; i < buf.length - n; i++) if (buf[i - 1] <= 0 && buf[i] > 0) { s = i; break; }
    g.strokeStyle = color; g.lineWidth = width * d; g.beginPath();
    for (let i = 0; i < n; i++) {
      const x = i * W / (n - 1), y = H / 2 - Math.max(-1, Math.min(1, buf[s + i] * gain)) * (H / 2 - 2 * d);
      i ? g.lineTo(x, y) : g.moveTo(x, y);
    }
    g.stroke();
  };
  E.taps.in.getFloatTimeDomainData(inBuf);
  E.taps.out.getFloatTimeDomainData(outBuf);
  trace(inBuf, 1024, C.lcdink2, 1, 2);
  trace(outBuf, 1024, C.accent, 1.5, 1.6);
}

function lcd(now, beat) {
  const lv = byId.in.level || 0, p = todb(lv);
  setRo('in', powered && p > -60 ? (p < 0 ? '−' : '+') + Math.abs(p).toFixed(0) + 'DB' : '−∞');
  const t = GX.tune;
  if (t && t.name) {
    const c = Math.round(t.cents);
    setRo('note', t.name + ' ' + (c > 0 ? '+' : c < 0 ? '−' : '±') + pad(Math.abs(c)) + '¢', Math.abs(t.cents) < 3);
  } else setRo('note', '—', false);
  if (frameN % 30 === 0) { setRo('lat', powered && E.ctx ? '~' + Math.round(E.latency().total * 1000) + 'MS' : '—'); drawInfo(); }
  const tv = S.mods.tempo.v;
  setRo('bpm', String(tv.bpm)); setRo('sig', tv.beats + '/4');
  if (dotsN !== tv.beats) { dotsN = tv.beats; ro.dots.replaceChildren(...Array.from({ length: Math.min(dotsN, 12) }, () => UI.el('i'))); }
  [...ro.dots.children].forEach((el, i) => { el.className = beat && beat.pos === i ? (beat.count ? 'acc' : 'on') : ''; });

  // centre message: count-in digits > transient note > status
  let m = '', big = false;
  if (beat && beat.count) { m = String(beat.n); big = true; }
  else if (now < noteT) m = noteMsg;
  else if (!powered) m = statusMsg || 'PRESS PWR TO START';
  else if (statusMsg) m = statusMsg;
  else if (muted) m = 'MUTED';
  const html = m ? `<span>${m}</span>` : '';
  if (msgEl.innerHTML !== html) msgEl.innerHTML = html;
  msgEl.classList.toggle('big', big);
}

// Activity dots on the CH buttons. If the selected channel stays silent while the other one is
// clearly being played (guitar plugged into input 2, say), switch over automatically.
const chBuf = new Float32Array(256), chHit = [0, 0], chLoud = [0, 0];
function chActivity(now) {
  for (let i = 0; i < 2; i++) {
    if (powered && E.src && E.chAn) {
      E.chAn[i].getFloatTimeDomainData(chBuf);
      let pk = 0; for (let j = 0; j < chBuf.length; j++) { const a = Math.abs(chBuf[j]); if (a > pk) pk = a; }
      if (pk > .003) chHit[i] = now;
      if (pk > .02) chLoud[i] = now;
    }
  }
  // only when the selected channel has been dead since the input opened and nobody picked it by hand
  const sel = S.io.ch === '1' ? 0 : S.io.ch === '2' ? 1 : -1, t0 = E.srcT || 0;
  if (sel >= 0 && !chManual && E.chans > 1 && chHit[sel] < t0 && now - chLoud[1 - sel] < 100 && now - t0 > 1500) {
    S.io.ch = sel ? '1' : '2'; E.setChannel(S.io.ch); drawCh(); save();
    note('SIGNAL FOUND ON CH ' + S.io.ch);
  }
  chBtns[0].classList.toggle('hit', now - chHit[0] < 120);
  chBtns[1].classList.toggle('hit', now - chHit[1] < 120);
  chBtns[2].classList.toggle('hit', now - Math.max(chHit[0], chHit[1]) < 120);
}

let raf = 0, frameN = 0, tail = 0;
function loop() {
  raf = powered || tail-- > 0 ? requestAnimationFrame(loop) : 0;
  const now = performance.now(), beat = E.ctx ? T.poll(E.ctx.currentTime) : null;
  frameN++;
  for (const m of mods) {
    const rt = rtOf(m, now);
    if (m.tick) m.tick(rt);
    if (m.vis && m.vis.live) drawVis(m, rt);
  }
  drawScope();
  lcd(now, beat);
  chActivity(now);
  if (!raf) idle();
}
function idle() {
  const now = performance.now();
  for (const m of mods) { const rt = rtOf(m, now); if (m.tick) m.tick(rt); if (m.vis) drawVis(m, rt); }
  drawScope(); lcd(now, null); chActivity(now);
}
// keep the centre message alive while idle (notes expire, status changes)
setInterval(() => { if (!raf) lcd(performance.now(), null); }, 250);

function layout() {
  UI.readColors();
  UI.fit(scope);
  for (const m of mods) if (cards[m.id].vis) UI.fit(cards[m.id].vis);
  for (const m of mods) paint(m.id);
  if (!raf) idle();
}
GX.on('tempo', () => { for (const m of mods) paint(m.id); });   // tempo-synced values re-render

/* ---------- boot ---------- */
if (!saved.mods) applyPatch('Clean');
for (const m of mods) { S.mods[m.id].preset = matchPreset(m); if (m.change) m.change(S.mods[m.id].v); }
if (!E.BUF[S.io.buf]) S.io.buf = 'min';
drawPatch(); drawChain(); drawCh(); drawBuf(); drawInfo();
layout();
addEventListener('resize', layout);
matchMedia('(prefers-color-scheme: dark)').addEventListener('change', layout);
D.init(S);
drawDevices();
refreshDevices();
D.watch(refreshDevices);
if (!D.supported) status('AUDIO INPUT UNSUPPORTED — USE CHROME OR EDGE');
})();
