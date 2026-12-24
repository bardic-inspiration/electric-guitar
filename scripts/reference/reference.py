#!/usr/bin/env python3
"""Compare the song patches with the records they are named after. See docs/reference-audio.md.

    reference.py fetch            previews from Spotify -> ref/clips/<id>.wav          (needs ffmpeg)
    reference.py split            guitar stems with Demucs -> ref/stems/                (needs demucs)
    reference.py notes            transcribe each guitar stem -> ref/notes/<id>.txt     (needs basic-pitch)
    reference.py calibrate        how much duller than the string model is a real guitar? Tries a few
                                  corrections, prints how well each lines the bank up with the records,
                                  and stores the chosen one (--di lp500) with what all patches share
    reference.py measure          every patch against its record: what is left once that is removed
    reference.py fit [NAME ...]   tone-control changes that would close part of the gap
    reference.py apply NAME ...   write the last fit of those patches into patches/factory.json

Work files go to ref/ in the repository (ignored by git: the clips are copyrighted), or $GX_REF.
Python needs numpy, scipy and soundfile; gx must be built (cmake --preset dsp).
"""
import json, os, pathlib, re, subprocess, sys, uuid
from concurrent.futures import ThreadPoolExecutor
import numpy as np, soundfile as sf
from scipy.optimize import lsq_linear
from scipy.signal import lfilter

ROOT = pathlib.Path(__file__).resolve().parents[2]
GX = os.environ.get('GX', str(ROOT / 'build-dsp' / 'tools' / 'gx'))
BANK = ROOT / 'patches' / 'factory.json'
WORK = pathlib.Path(os.environ.get('GX_REF', ROOT / 'ref'))
STEMS = WORK / 'stems' / 'htdemucs_6s'
CENTERS = np.array([100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000], float)
W = np.zeros(len(CENTERS)); W[1:17] = 1; W[1] = W[16] = 0.5     # trusted: 125 Hz .. 4 kHz, the ends at half weight
SHRINK = 0.6          # a fit closes this much of the gap: the stems have bleed and the part is a transcription
LAMBDA = 0.5          # what moving a control by its scale must buy, in dB^2 of mean-square gap


def tracks():
    rows = [l.split('\t') for l in (pathlib.Path(__file__).parent / 'tracks.tsv').read_text(encoding='utf-8').splitlines() if l.strip() and not l.startswith('#')]
    return [(r[0], r[1]) for r in rows]

def have_notes(): return [(n, t) for n, t in tracks() if (WORK / 'notes' / (t + '.txt')).exists()]

def scenes(name):
    out = subprocess.run([GX, 'info'], capture_output=True, text=True, check=True).stdout
    return ['a', 'b'] if re.search(r'^\s+\S.*?\s%s\s+A/B' % re.escape(name), out, re.M) else ['a']

def load(path):
    x, sr = sf.read(str(path), always_2d=True)
    return x.astype(np.float64), sr

def third_octaves(x, sr, size=4096):
    """Third-octave levels, dB relative to the total from 100 Hz to 5 kHz. Power is averaged over the
    channels (not taken from their sum, where chorus and doubling would cancel) and over Hann windows."""
    w = np.hanning(size); acc = np.zeros(size // 2 + 1)
    for c in range(x.shape[1]):
        for at in range(0, len(x) - size, size // 2): acc += np.abs(np.fft.rfft(x[at:at + size, c] * w)) ** 2
    f = np.fft.rfftfreq(size, 1 / sr)
    p = np.array([acc[(f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))].sum() for c in CENTERS])
    return 10 * np.log10(np.maximum(p, 1e-20) / p[:18].sum())

def centred(d): return d - (d * W).sum() / W.sum()          # shape only: level is not compared
def rms(r): return float(np.sqrt((r ** 2 * W).sum() / W.sum()))

def stem_spectrum(tid):
    cache = WORK / 'stemspec' / (tid + '.json'); cache.parent.mkdir(parents=True, exist_ok=True)
    if cache.exists(): return json.loads(cache.read_text())
    d = STEMS / tid
    en = {s: float(np.mean(load(d / (s + '.wav'))[0] ** 2)) for s in ['bass', 'drums', 'guitar', 'other', 'piano', 'vocals']}
    info = dict(spec=third_octaves(*load(d / 'guitar.wav')).tolist(), share={k: 10 * np.log10(v / sum(en.values()) + 1e-12) for k, v in en.items()})
    cache.write_text(json.dumps(info))
    return info

# ---- the part, played on the string model ----

def di(tid, kind):
    """The transcribed part as a dry guitar signal. kind: 'raw', 'lp<Hz>' (6 dB per octave above it)
    or 'sh<Hz>_<dB>' (a high shelf cut)."""
    raw = WORK / 'di' / (tid + '.wav'); raw.parent.mkdir(parents=True, exist_ok=True)
    if not raw.exists():
        subprocess.run([GX, 'render', '--notes', str(WORK / 'notes' / (tid + '.txt')), '--sr', '44100', '--tail', '0', '--bits', '32', '--out', str(raw),
                        '--set', 'noise.on=0', '--set', 'cab.on=0', '--set', 'reverb.on=0', '--set', 'out.vol=0'], check=True, capture_output=True)
    if kind == 'raw': return raw
    out = WORK / 'di' / ('%s.%s.wav' % (tid, kind))
    if out.exists(): return out
    x, sr = load(raw); x = x[:, 0]
    if kind.startswith('sh'):
        fc, db = map(float, kind[2:].split('_'))
        g = 10 ** (-db / 20); kq = np.tan(np.pi * fc / sr) * np.sqrt(g)
        y = lfilter([(g + kq) / (1 + kq), (kq - g) / (1 + kq)], [1, (kq - 1) / (1 + kq)], x)
    else:
        a = np.exp(-2 * np.pi * float(kind[2:]) / sr)
        y = lfilter([1 - a], [1, -a], x)
    y *= 0.25 / np.abs(y).max()          # a player would turn the input back up
    sf.write(str(out), y.astype(np.float32), sr, subtype='FLOAT')
    return out

def patch_spectrum(name, tid, kind, scene='a', sets=()):
    out = WORK / 'renders' / (uuid.uuid4().hex + '.wav'); out.parent.mkdir(parents=True, exist_ok=True)
    cmd = [GX, 'render', '--bank', str(BANK), '--patch', name, '--in', str(di(tid, kind)), '--out', str(out), '--tail', '0', '--bits', '32']
    if scene == 'b': cmd += ['--scene', 'b']
    for s in sets: cmd += ['--set', s]
    subprocess.run(cmd, check=True, capture_output=True)
    y, sr = load(out); out.unlink()
    return third_octaves(y, sr)

def common():
    f = WORK / 'common.json'
    if not f.exists(): sys.exit('run "reference.py calibrate" first')
    c = json.loads(f.read_text())
    return c['kind'], np.array(c['common'])

def gap(name, tid, kind, scene='a', sets=()):
    return centred(patch_spectrum(name, tid, kind, scene, sets) - np.array(stem_spectrum(tid)['spec']))

# ---- commands ----

def cmd_fetch(args):
    import urllib.request
    (WORK / 'clips').mkdir(parents=True, exist_ok=True)
    for name, tid in tracks():
        wav = WORK / 'clips' / (tid + '.wav')
        if wav.exists(): continue
        page = urllib.request.urlopen(urllib.request.Request('https://open.spotify.com/embed/track/' + tid, headers={'User-Agent': 'Mozilla/5.0'})).read().decode('utf-8', 'replace')
        m = re.search(r'https://p\.scdn\.co/mp3-preview/[A-Za-z0-9?=&_-]+', page)
        if not m: print('no preview:', name); continue
        mp3 = wav.with_suffix('.mp3'); mp3.write_bytes(urllib.request.urlopen(m.group(0)).read())
        subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-i', str(mp3), '-ar', '44100', '-ac', '2', str(wav)], check=True)
        print(name)

def cmd_split(args):
    clips = [str(WORK / 'clips' / (t + '.wav')) for _, t in tracks() if (WORK / 'clips' / (t + '.wav')).exists() and not (STEMS / t / 'guitar.wav').exists()]
    if clips: subprocess.run([sys.executable, '-m', 'demucs', '-n', 'htdemucs_6s', '-d', 'cpu', '--shifts', '0', '-o', str(WORK / 'stems')] + clips, check=True)

def cmd_notes(args):
    import basic_pitch
    from basic_pitch.inference import predict, Model
    model = Model(pathlib.Path(basic_pitch.ICASSP_2022_MODEL_PATH).parent / 'nmp.onnx')
    (WORK / 'notes').mkdir(parents=True, exist_ok=True)
    for name, tid in tracks():
        out = WORK / 'notes' / (tid + '.txt')
        if out.exists() or not (STEMS / tid / 'guitar.wav').exists(): continue
        _, _, notes = predict(str(STEMS / tid / 'guitar.wav'), model, minimum_frequency=75, maximum_frequency=1400)
        out.write_text('# %s: start  length  midi  velocity\n' % name + ''.join('%.3f %.3f %d %.2f\n' % (n[0], n[1] - n[0], n[2], min(1.0, 0.25 + n[3])) for n in sorted(notes)))
        print(name, len(notes))

def cmd_calibrate(args):
    chosen = args[args.index('--di') + 1] if '--di' in args else 'lp500'
    kinds = ['raw', 'sh700_6', 'sh700_12', 'sh700_18', 'lp1000', 'lp500', 'lp300']
    songs = have_notes()
    print('%-9s %5s %5s | median of (patch - record), %s Hz' % ('guitar', 'gap', 'left', ' '.join('%d' % c for c in CENTERS[1:17:3])))
    for kind in kinds:
        with ThreadPoolExecutor(os.cpu_count()) as ex: M = np.array(list(ex.map(lambda s: gap(s[0], s[1], kind), songs)))
        med = np.median(M, axis=0)
        print('%-9s %5.2f %5.2f | ' % (kind, np.sqrt(np.mean([rms(m) ** 2 for m in M])), np.sqrt(np.mean([rms(m - med) ** 2 for m in M]))) + ' '.join('%+5.1f' % v for v in med[1:17:3]))
        if kind == chosen: (WORK / 'common.json').write_text(json.dumps(dict(kind=kind, common=med.tolist())))
    print('stored: %s. "gap" is the RMS difference over all songs, "left" what remains once the part every patch shares is removed.' % chosen)

def cmd_measure(args):
    kind, com = common()
    jobs = [(n, t, sc) for n, t in have_notes() for sc in scenes(n)]
    with ThreadPoolExecutor(os.cpu_count()) as ex: R = list(ex.map(lambda j: gap(j[0], j[1], kind, j[2]) - com, jobs))
    print('%-26s %5s %5s %4s | %s' % ('patch - record, dB', 'gtr', 'other', 'rms', ' '.join('%5d' % c for c in CENTERS[1:17])))
    for (n, t, sc), r in zip(jobs, R):
        sh = stem_spectrum(t)['share']
        print('%-26s %5.1f %5.1f %4.1f | ' % ((n + (' (B)' if sc == 'b' else ''))[:26], sh['guitar'], sh['other'], rms(r)) + ' '.join('%+5.1f' % v for v in r[1:17]))
    (WORK / 'measure.json').write_text(json.dumps({n + ('|b' if sc == 'b' else ''): r.tolist() for (n, t, sc), r in zip(jobs, R)}))
    print('mean %.2f dB' % np.mean([rms(r) for r in R]))

def show(name):
    out = subprocess.run([GX, 'show', '--bank', str(BANK), '--patch', name], capture_output=True, text=True, check=True).stdout
    return {l.split('=')[0]: float(l.split('=')[1]) for l in out.split()}

def controls(v):
    """The smooth tone controls a patch has switched on: (lin|log, scale, largest move, low, high)."""
    P = {}
    if v.get('amp.on'):
        for k in ['bass', 'mid', 'treble', 'pres']: P['amp.' + k] = ('lin', 0.15, 0.25, 0.05, 0.95)
    if v.get('eq.on'):
        for k in ['low', 'mid', 'high']: P['eq.' + k] = ('lin', 3.0, 5.0, -12, 12)
        if abs(v['eq.mid']) >= 1.5: P['eq.freq'] = ('log', 0.3, 0.6, 250, 4000)
    if v.get('cab.on'):
        P['cab.mic'] = ('lin', 0.2, 0.3, 0.0, 1.0)
        if v['cab.highcut'] * (0.8 + 0.4 * v['cab.mic']) < 4600: P['cab.highcut'] = ('log', 0.3, 0.6, 2500, 9000)   # only where it reaches below 4 kHz
    if v.get('drive.on'): P['drive.tone'] = ('lin', 0.15, 0.25, 0.05, 0.95)
    if v.get('filter.on') and v['filter.mode'] in (0, 3): P['filter.freq'] = ('log', 0.4, 1.0, 200, 3000)
    return P

def moved(base, spec, d): return float(min(max(base * 2 ** d if spec[0] == 'log' else base + d, spec[3]), spec[4]))

def rounded(key, v):
    if key in ('eq.low', 'eq.mid', 'eq.high'): return round(v * 2) / 2
    if key in ('eq.freq', 'filter.freq'): return float(round(v / 10) * 10)
    if key == 'cab.highcut': return float(round(v / 100) * 100)
    return round(v, 2)

def material(key, a, b):
    if key in ('eq.low', 'eq.mid', 'eq.high'): return abs(b - a) >= 1.0
    if key in ('eq.freq', 'filter.freq', 'cab.highcut'): return abs(b / a - 1) >= 0.08
    return abs(b - a) >= (0.06 if key == 'cab.mic' else 0.05)

def fit(name, tid):
    kind, com = common()
    stem = np.array(stem_spectrum(tid)['spec'])
    v0 = show(name); P = controls(v0); keys = list(P)
    spec_at = lambda vals: patch_spectrum(name, tid, kind, 'a', ['%s=%g' % (k, vals[k]) for k in keys])
    cur = {k: v0[k] for k in keys}
    s0 = s = spec_at(cur)
    r0 = centred(s0 - stem) - com
    goal = s0 - SHRINK * r0
    sw = np.sqrt(W / W.sum())
    for _ in range(2):          # the controls interact and the amp is not linear: linearise twice
        def col(k):
            up = dict(cur); up[k] = moved(cur[k], P[k], 0.5 * P[k][1])
            dn = dict(cur); dn[k] = moved(cur[k], P[k], -0.5 * P[k][1])
            span = (np.log2(up[k] / dn[k]) if P[k][0] == 'log' else up[k] - dn[k]) / P[k][1]
            return centred(spec_at(up) - spec_at(dn)) / span if abs(span) > 1e-6 else np.zeros(len(CENTERS))
        with ThreadPoolExecutor(os.cpu_count()) as ex: J = np.array(list(ex.map(col, keys))).T
        off = np.array([(np.log2(cur[k] / v0[k]) if P[k][0] == 'log' else cur[k] - v0[k]) / P[k][1] for k in keys])
        lim = np.array([P[k][2] / P[k][1] for k in keys])
        d = lsq_linear(np.vstack([J * sw[:, None], np.sqrt(LAMBDA) * np.eye(len(keys))]), np.concatenate([centred(goal - s) * sw, -np.sqrt(LAMBDA) * off]), bounds=(-lim - off, lim - off)).x
        cur = {k: moved(cur[k], P[k], d[i] * P[k][1]) for i, k in enumerate(keys)}
        s = spec_at(cur)
    cur = {k: rounded(k, cur[k]) for k in keys}
    r1 = centred(spec_at(cur) - stem) - com
    return dict(before=rms(r0), after=rms(r1), changes={k: [v0[k], cur[k]] for k in keys if material(k, v0[k], cur[k])})

def cmd_fit(args):
    f = WORK / 'fit.json'
    done = json.loads(f.read_text()) if f.exists() else {}
    for name, tid in have_notes():
        if args and name not in args: continue
        done[name] = r = fit(name, tid)
        print('%-26s %4.1f -> %4.1f   ' % (name, r['before'], r['after']) + '  '.join('%s %g > %g' % (k, a, b) for k, (a, b) in r['changes'].items()), flush=True)
        f.write_text(json.dumps(done, indent=1, ensure_ascii=False))

def value_end(text, at):
    if text[at] == '"':
        j = at + 1
        while text[j] != '"': j += 2 if text[j] == '\\' else 1
        return j + 1
    if text[at] in '[{':
        depth, j, quoted = 0, at, False
        while True:
            c = text[j]
            if quoted: j += c == '\\'; quoted = c != '"'
            elif c == '"': quoted = True
            elif c in '[{': depth += 1
            elif c in ']}':
                depth -= 1
                if depth == 0: return j + 1
            j += 1
    return re.compile(r'[-\w.]+').match(text, at).end()

def number(v): return '%d' % round(v) if abs(v - round(v)) < 1e-9 else ('%.2f' % v).rstrip('0').rstrip('.')

def edit_patch(block, changes):
    """Sets module.key values in the patch's scene A, keeping the file's hand formatting."""
    a = block.index('{', block.index('"fx":')); b = value_end(block, a)
    body = block[a:b]
    for mod in sorted({k.split('.')[0] for k in changes}):
        m = re.search(r'"%s":\s*' % mod, body)
        s, e = m.end(), value_end(body, m.end())
        val = json.loads(body[s:e])
        preset, over = (val, {}) if isinstance(val, str) else (val[0], val[1] if len(val) > 1 else {}) if isinstance(val, list) else (None, val)
        over.update({k.split('.')[1]: v for k, v in changes.items() if k.split('.')[0] == mod})
        inner = '{ ' + ', '.join('%s: %s' % (json.dumps(k), number(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else json.dumps(v, ensure_ascii=False)) for k, v in over.items()) + ' }'
        body = body[:s] + ('[%s, %s]' % (json.dumps(preset, ensure_ascii=False), inner) if preset is not None else inner) + body[e:]
    return block[:a] + body + block[b:]

def cmd_apply(args):
    done = json.loads((WORK / 'fit.json').read_text())
    def fix(m):
        name = json.loads(re.search(r'"name":\s*("(?:[^"\\]|\\.)*")', m.group(0)).group(1))
        ch = {k: b for k, (a, b) in done.get(name, {}).get('changes', {}).items()} if name in args else {}
        return edit_patch(m.group(0), ch) if ch else m.group(0)
    BANK.write_text(re.sub(r'\{ "name":.*?(?=\n\{ "name"|\n\n//|\n\] \})', fix, BANK.read_text(encoding='utf-8'), flags=re.S), encoding='utf-8')
    print('now: python3 scripts/level.py, then gx_tests patches.golden --update')

if __name__ == '__main__':
    cmds = {k[4:]: v for k, v in globals().items() if k.startswith('cmd_')}
    if len(sys.argv) < 2 or sys.argv[1] not in cmds: sys.exit(__doc__)
    cmds[sys.argv[1]](sys.argv[2:])
