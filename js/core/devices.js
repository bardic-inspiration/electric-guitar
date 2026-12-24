/* GX-01 · audio devices: enumeration, auto-selection, opening the guitar input.

   Selection rule, per direction (in / out), each time the device list changes:
     1. a device that just appeared (plugged in now, or since the last session)  → select it
     2. otherwise the current / last-used device, if it is still present         → keep it
     3. otherwise (input only) the first device that looks like an audio interface
     4. otherwise the system default                                               */
(() => {
'use strict';
const md = navigator.mediaDevices;
const KIND = { in: 'audioinput', out: 'audiooutput' };
const IFACE = /focusrite|scarlett|clarett|vocaster|audient|\bevo\b|\bid\s?(4|14|22|24|44)\b|behringer|\bumc\s?\d|u-phoria|steinberg|\bur\s?\d|presonus|audiobox|studio ?\d+c?\b|motu|\bm[246]\b|universal audio|\bvolt\b|apollo|arturia|minifuse|tascam|zoom|roland|rubix|komplete|native instruments|line ?6|\bpod\b|helix|hx stomp|boss|katana|\bgt-|irig|rocksmith|real ?tone|guitar|instrument|hi-?z|nux|mooer|positive grid|\bspark\b|fender|mustang|yamaha|\bthr\b|\bssl\b|solid state logic|apogee|antelope|\brme\b|babyface|fireface|m-audio|air 192|mackie|\besi\b|usb audio codec|audio interface/i;

const D = GX.devices = {
  supported: !!(md && md.getUserMedia && md.enumerateDevices),
  canSink: !!(window.AudioContext && 'setSinkId' in AudioContext.prototype),
  list: { in: [], out: [] },
  sel: { in: null, out: null },
  labeled: false,
};
const prev = { in: null, out: null };   // ids present at the last labelled enumeration this session
let S = null;                           // app state: { io: { in, out }, seen: { in: {id: t}, out: {...} } }

D.init = state => { S = state; };
D.clean = label => (label || '').replace(/\s*\([0-9a-f]{4}:[0-9a-f]{4}\)\s*$/i, '').replace(/^Default - /, 'Default · ');

/* Re-read the device list and apply the selection rule.
   Returns { in, out } = selection changed, and { added: { in, out } } = changed because a device appeared. */
D.refresh = async () => {
  const changed = { in: false, out: false, added: { in: false, out: false } };
  if (!D.supported) return changed;
  let all = [];
  try { all = await md.enumerateDevices(); } catch { return changed; }
  for (const k of ['in', 'out']) {
    const devs = all.filter(d => d.kind === KIND[k] && d.deviceId !== 'communications' && d.deviceId);
    D.list[k] = devs;
    if (!devs.some(d => d.label)) continue;          // no permission yet: ids/labels are meaningless
    D.labeled = true;
    const ids = devs.map(d => d.deviceId), real = ids.filter(id => id !== 'default');
    const seen = S.seen[k], now = Date.now(), history = Object.keys(seen).length > 0;
    let pick = null;

    const added = prev[k] ? real.filter(id => !prev[k].has(id))   // plugged in during this session
      : history ? real.filter(id => !seen[id]) : [];               // plugged in since last session
    if (added.length) pick = added[added.length - 1];
    if (!pick && D.sel[k] && ids.includes(D.sel[k])) pick = D.sel[k];
    if (!pick && S.io[k] && ids.includes(S.io[k])) pick = S.io[k];
    if (!pick && k === 'in') { const d = devs.find(d => d.deviceId !== 'default' && IFACE.test(d.label)); if (d) pick = d.deviceId; }
    if (!pick) pick = ids.includes('default') ? 'default' : ids[0] || null;

    for (const id of real) if (!seen[id]) seen[id] = now;
    prev[k] = new Set(real);
    if (pick !== D.sel[k]) { D.sel[k] = pick; changed[k] = true; changed.added[k] = added.includes(pick); }
    S.io[k] = pick;
  }
  return changed;
};

/* Explicit user choice from a dropdown. */
D.choose = (k, id) => { D.sel[k] = id; S.io[k] = id; };

/* Open the guitar input with every voice-processing stage disabled. */
D.open = async (id, sampleRate) => {
  const audio = {
    echoCancellation: false, noiseSuppression: false, autoGainControl: false, voiceIsolation: false,
    channelCount: { ideal: 2 }, latency: { ideal: 0 },
  };
  if (sampleRate) audio.sampleRate = { ideal: sampleRate };
  if (id && id !== 'default') audio.deviceId = { exact: id };
  try { return await md.getUserMedia({ audio, video: false }); }
  catch (e) {
    if (e && (e.name === 'OverconstrainedError' || e.name === 'NotFoundError') && audio.deviceId) {
      delete audio.deviceId;
      return md.getUserMedia({ audio, video: false });
    }
    throw e;
  }
};

D.watch = fn => {
  if (!D.supported) return;
  let t = 0;
  md.addEventListener('devicechange', () => { clearTimeout(t); t = setTimeout(fn, 350); });
};
})();
