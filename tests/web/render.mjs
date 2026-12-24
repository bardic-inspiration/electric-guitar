// Runs one of the web version's AudioWorklet processors offline, so the C++ port can be compared
// against the original sample for sample (tests/test_parity.cpp).
//
//   node render.mjs <repo root> <module js> <processor> <sample rate> <params json> <in.f32> <out.f32>
//
// Input: mono 32-bit float samples. Output: interleaved stereo 32-bit float.
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';

const [, , root, moduleFile, procName, srArg, paramsJson, inPath, outPath] = process.argv;
const sampleRate = Number(srArg);
const registry = {};
const sandbox = {
  sampleRate, console, Math, Float32Array, Float64Array, Object, Array, JSON, String, Number,
  setTimeout, clearTimeout,
  document: { querySelector: () => null, addEventListener() {} },
  localStorage: { getItem: () => null, setItem() {} },
  navigator: {},
  AudioWorkletProcessor: class { constructor() { this.port = { postMessage() {}, onmessage: null }; } },
  registerProcessor: (name, cls) => { registry[name] = cls; },
};
sandbox.window = sandbox;
vm.createContext(sandbox);
for (const f of ['js/core/gx.js', moduleFile])
  vm.runInContext(fs.readFileSync(path.join(root, f), 'utf8'), sandbox, { filename: f });
for (const fn of sandbox.GX.worklets) fn();           // each one calls registerProcessor()
const Proc = registry[procName];
if (!Proc) { console.error('no processor ' + procName); process.exit(2); }

const given = JSON.parse(paramsJson);
const proc = new Proc({ processorOptions: {} });
const P = {};
for (const d of Proc.parameterDescriptors || []) P[d.name] = new Float32Array([d.name in given ? given[d.name] : d.defaultValue]);
// the mod processor eases three of its values in over a few blocks; start it settled, as the
// C++ module starts
if (procName === 'gx-mod') { proc.d = P.depth[0]; proc.f = P.fdbk[0]; proc.m = P.mix[0]; }

const raw = fs.readFileSync(inPath);
const x = new Float32Array(raw.buffer, raw.byteOffset, raw.byteLength >> 2);
const out = new Float32Array(x.length * 2);
const N = 128;
for (let at = 0; at + N <= x.length; at += N) {
  const i0 = x.slice(at, at + N), oL = new Float32Array(N), oR = new Float32Array(N);
  proc.process([[i0]], [[oL, oR]], P);
  for (let i = 0; i < N; i++) { out[(at + i) * 2] = oL[i]; out[(at + i) * 2 + 1] = oR[i]; }
}
fs.writeFileSync(outPath, Buffer.from(out.buffer));
