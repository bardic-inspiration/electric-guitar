#!/usr/bin/env python3
"""How well does the Listen page hear? See docs/listening.md.

    listening.py fetch      three electric guitars recorded direct, note by note (CC0), from GitHub    (needs git)
    listening.py make       play notes, chords, arpeggios, melodies and progressions on them
    listening.py run        what `gx listen` makes of that: right, silent, wrong, how soon, which key
    listening.py songs      keys of the example songs: the chords of nine of them on the sampled guitars, and,
                            after reference.py fetch and split, the guitar in the recordings themselves

Work files go to ref/listen (ignored by git), or $GX_REF/listen. Python needs numpy, scipy and soundfile;
gx must be built (cmake --preset dsp).
"""
import collections, json, os, pathlib, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np, soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parents[1]
GX = os.environ.get('GX', str(ROOT / 'build-dsp' / 'tools' / 'gx'))
REF = pathlib.Path(os.environ.get('GX_REF', ROOT / 'ref')); WORK = REF / 'listen'; SET = WORK / 'set'
SR = 44100
FLAT = 'C C# D Eb E F F# G Ab A Bb B'.split(); SHARP = 'C C# D D# E F F# G G# A A# B'.split()
PC = {n: i for names in (FLAT, SHARP) for i, n in enumerate(names)}
GUITARS = {'epiphone': ('karoryfer.emilyguitar', 'notes/*.wav', 0), 'hofner': ('karoryfer.black-and-green-guitars', 'Samples/black/ord/*.wav', -12),
           'gretsch': ('karoryfer.black-and-green-guitars', 'Samples/green/ord/*.wav', -12)}      # name in the files, octaves off
VEL = {'p': .45, 'mp': .6, 'mf': .8, 'f': 1.}
STRINGS = [40, 45, 50, 55, 59, 64]
TONES = {'': [0, 4, 7], 'm': [0, 3, 7], '5': [0, 7], '7': [0, 4, 7, 10], 'm7': [0, 3, 7, 10], 'maj7': [0, 4, 7, 11], 'sus2': [0, 2, 7], 'sus4': [0, 5, 7], 'dim': [0, 3, 6], 'add9': [0, 2, 4, 7]}
SHAPES = {   # string of the root, frets above it
    '': ['0 022100', '1 x02220', '2 xx0232'], 'm': ['0 022000', '1 x02210', '2 xx0231'], '7': ['0 020100', '1 x02020', '2 xx0212'], 'm7': ['0 020000', '1 x02010', '2 xx0211'],
    'maj7': ['0 0x110x', '1 x02120', '2 xx0222'], 'sus4': ['0 022200', '1 x02230', '2 xx0233'], 'sus2': ['1 x02200', '2 xx0230'], '5': ['0 022xxx', '1 x022xx', '0 02xxxx', '1 x02xxx'],
    'dim': ['1 x0121x', '2 xx0131'], 'add9': ['0 022102', '1 x02420']}
OPEN = {'C': 'x32010', 'A': 'x02220', 'G': '320003', 'E': '022100', 'D': 'xx0232', 'Am': 'x02210', 'Em': '022000', 'Dm': 'xx0231', 'C7': 'x32310', 'G7': '320001', 'B7': 'x21202', 'Cmaj7': 'x32000',
        'Fmaj7': 'xx3210', 'Gmaj7': '320002', 'Em7': '022030', 'Cadd9': 'x32030', 'Gadd9': '3x0203', 'G/B': 'x20003', 'D/F#': '2x0232', 'C/E': '032010', 'C/G': '332010', 'Am/G': '302210', 'A/C#': 'x4222x'}
PROGRESSIONS = {'major': ['1 5 6m 4', '1 4 5 5', '1 6m 4 5', '1 b7 4 1', '2m7 57 1maj7 1maj7', '17 17 47 17 57 47 17 57', '1 3m 4 5'], 'minor': ['1m b6 b3 b7', '1m b7 b6 5', '1m 4m 5m 1m', '1m7 4m7', '1m b7 b6 b7', '15 b35 45 b65']}
DEGREE = {'1': 0, '2': 2, 'b3': 3, '3': 4, '4': 5, '5': 7, 'b6': 8, '6': 9, 'b7': 10}
# the harmony of the example songs, simplified: from the pages named in docs/listening.md
SONGS = {'Just Like Heaven': ('A major', 'A E Bm D'), "Friday I'm in Love": ('D major', 'D G D A Bm G D A'), 'Semi-Charmed Life': ('G major', 'G D C C'), 'Reptilia': ('B minor', 'Bm Bm E E'),
         'Weird Fishes': ('E minor', 'Em7 F#m7 A A'), '12:51': ('E major', 'E A F#m B'), 'Guitar Town': ('G major', 'G C G D'), "Boys Don't Cry": ('A major', 'A Bm C#m D'), 'Copperhead Road': ('D major', 'D D G D')}
RECORDINGS = {'Just Like Heaven': 'A major', "Friday I'm in Love": 'Eb major', 'Age of Consent': 'D major', 'Regret': 'C major', 'Reptilia': 'B minor', '12:51': 'E major', 'Plug in Baby': 'B minor', 'Weird Fishes': 'E minor',
              'Semi-Charmed Life': 'G major', 'Guitar Town': 'G major', "Boys Don't Cry": 'A major', 'Copperhead Road': 'D major', 'Knights of Cydonia': 'E minor', 'Paranoid Android': 'G minor', 'Ceremony': 'C major'}

def frets(s): return [n + int(f) for n, f in zip(STRINGS, s) if f != 'x']
def parse(name):                                  # 'F#m7/C#' -> root, type
    m = re.match(r'([A-G][#b]?)([^/]*)', name); return PC[m[1]], m[2]
def voicings(name):
    root, kind = parse(name); out = [frets(OPEN[name])] if name in OPEN else []
    if '/' in name: return out
    for s in SHAPES[kind]:
        st, fr = s.split(); up = (root - STRINGS[int(st)]) % 12
        v = [n + up for n in frets(fr)]
        if v not in out and up < 11: out.append(v)
    return out

# ---- the guitars ----

def cmd_fetch(_):
    for repo in sorted({g[0] for g in GUITARS.values()}):
        d = WORK / 'samples' / repo
        if d.exists(): continue
        subprocess.run(['git', 'clone', '-q', '--depth', '1', '--no-checkout', 'https://github.com/sfzinstruments/' + repo, str(d)], check=True)
        (d / '.git' / 'info' / 'attributes').write_text('* -text -eol\n')          # its own would change line ends inside the wav files
        subprocess.run(['git', '-C', str(d), 'checkout', '-q', 'HEAD', '--', '.'], check=True)
        print(repo)

class Guitar:
    def __init__(self, name):
        repo, pattern, off = GUITARS[name]; self.notes = collections.defaultdict(list); self.cache = {}
        for p in sorted((WORK / 'samples' / repo).glob(pattern)):
            pitch, vel, _ = p.stem.replace('twang_', '').split('_')
            m = re.match(r'([a-g]b?)(\d)', pitch); n = 'c db d eb e f gb g ab a bb b'.split().index(m[1]) + 12 * (int(m[2]) + 1) + off
            self.notes[n].append((VEL[vel], p))
    def pluck(self, midi, seconds, vel, rng, cents=0.):
        near = min(self.notes, key=lambda n: abs(n - midi)); c = [p for v, p in self.notes[near] if abs(v - vel) < .25] or [self.notes[near][0][1]]
        p = c[rng.integers(len(c))]
        if p not in self.cache: x = sf.read(str(p), always_2d=True)[0][:, 0]; self.cache[p] = x / max(np.abs(x[:SR // 2]).max(), 1e-3)
        x = self.cache[p] * vel; r = 2 ** ((midi + cents / 100 - near) / 12)
        x = np.interp(np.arange(0, len(x) - 1, r), np.arange(len(x)), x)[:int(seconds * SR)].copy(); f = min(len(x), int(.015 * SR)); x[-f:] *= np.linspace(1, 0, f)
        return x

class Tape:
    """A recording under construction, on a guitar a little out of tune, with what is played when."""
    def __init__(self, guitar, seconds, rng): self.g, self.rng, self.x, self.lab = guitar, rng, np.zeros(int((seconds + 1) * SR)), []; self.det = rng.uniform(-18, 18) + rng.uniform(-5, 5, 6)
    def note(self, midi, at, seconds, vel):
        x = self.g.pluck(midi, seconds, vel, self.rng, self.det[min(5, max(0, (midi - 40) // 5))]); i = int(at * SR); n = min(len(x), len(self.x) - i)
        if n > 0: self.x[i:i + n] += x[:n]
    def strum(self, notes, at, seconds, vel, up=False):
        gap = self.rng.uniform(.004, .024)
        for k, m in enumerate(notes[::-1] if up else notes):
            if k == 0 or len(notes) < 5 or self.rng.random() > .05: self.note(m, at + k * gap, seconds, vel * self.rng.uniform(.75, 1))      # now and then a string is missed
    def save(self, name):
        x = self.x / np.abs(self.x).max() * 10 ** (self.rng.uniform(-20, -8) / 20); t = np.arange(len(x)) / SR; hz = self.rng.choice([50, 60])
        for h, a in ((1, 1), (2, .5), (3, .7), (5, .4), (7, .2)): x = x + 10 ** (-66 / 20) * a * np.sin(2 * np.pi * hz * h * t)      # hum and hiss
        x = x + self.rng.normal(0, 10 ** (-78 / 20), len(x))
        sf.write(str(SET / (name + '.wav')), x.astype(np.float32), SR, subtype='FLOAT'); (SET / (name + '.json')).write_text(json.dumps(self.lab))

def song(tape, chords, seconds, bpm):
    beat = 60 / bpm; hits = [0, 1, 1.5, 2.5, 3, 3.5, 4]; grip = {}
    for b in range(max(len(chords) * 2, int(seconds / 4 / beat))):
        c = chords[b % len(chords)]; at = .2 + b * 4 * beat; v = voicings(c); grip.setdefault(c, v[tape.rng.integers(min(2, len(v)))])
        for h, nx in zip(hits, hits[1:]): tape.strum(grip[c], at + h * beat, (nx - h) * beat + .01, .95 if h in (0, 3) else .7, h % 1 != 0)
        tape.lab.append((at, at + 4 * beat, 'chord', c))

def key_name(k, mode): return ('C Db D Eb E F F# G Ab A Bb B' if mode == 'major' else 'C C# D Eb E F F# G G# A Bb B').split()[k] + ' ' + mode

def cmd_make(_):
    SET.mkdir(parents=True, exist_ok=True); keys = {}
    for gi, name in enumerate(GUITARS):
        g = Guitar(name); rng = np.random.default_rng(gi + 1)
        for v, vel in enumerate((.95, .5)):
            t = Tape(g, 47 * .55, rng)
            for i, m in enumerate(rng.permutation(np.arange(40, 87))): t.note(int(m), .2 + i * .55, .54, vel); t.lab.append((.2 + i * .55, .75 + i * .55, 'note', int(m)))
            t.save('notes.%s.%d' % (name, v))
        items = [(FLAT[r] + k, v) for r in range(12) for k in SHAPES for v in voicings(FLAT[r] + k)] + [(k, frets(s)) for k, s in OPEN.items() if '/' in k]; order = rng.permutation(len(items))
        for f in range(0, len(items), 12):
            t = Tape(g, 12 * 1.4, rng)
            for i, k in enumerate(order[f:f + 12]): t.strum(items[k][1], .2 + i * 1.4, 1.39, rng.uniform(.5, 1)); t.lab.append((.2 + i * 1.4, 1.6 + i * 1.4, 'chord', items[k][0]))
            t.save('chords.%s.%02d' % (name, f // 12))
        for k in range(12):
            t = Tape(g, 13, rng); at = .2; st = 30 / rng.uniform(85, 140)
            for c in range(4):
                kinds = ['', 'm', '7', 'm7', 'maj7', 'add9']; ch = FLAT[(k * 7 + c * 5) % 12] + (kinds[(k + c * 3) % 6] if c % 2 else kinds[(k + c) % 2]); v = voicings(ch); v = v[rng.integers(len(v))]
                for i, s in enumerate([0, 2, 3, 4, 5, 4, 3, 2]): t.note(v[min(s, len(v) - 1)], at + i * st, (8 - i) * st, rng.uniform(.6, .95))
                t.lab.append((at, at + 8 * st, 'arpeggio', ch)); at += 8 * st
            t.save('arpeggios.%s.%02d' % (name, k))
        for mode in PROGRESSIONS:
            for k in range(12):
                p = PROGRESSIONS[mode][(k + gi) % len(PROGRESSIONS[mode])]; chords = [FLAT[(k + DEGREE[m[1]]) % 12] + m[2] for m in (re.match(r'(b?\d)(.*)', c) for c in p.split())]
                t = Tape(g, 45, rng); song(t, chords, 30, rng.uniform(80, 140)); n = 'progressions.%s.%s%02d' % (name, mode, k); t.save(n); keys[n] = key_name(k, mode)
                scale = {'major': ([0, 2, 4, 5, 7, 9, 11], [0, 2, 4, 7, 9]), 'minor': ([0, 2, 3, 5, 7, 8, 10], [0, 3, 5, 7, 10])}[mode][k % 2]; ns = [m for m in range(45, 80) if (m - k) % 12 in scale]
                home = [i for i, m in enumerate(ns) if (m - k) % 12 == 0]; i = home[len(home) // 2]; t = Tape(g, 31, rng); at = .2; beat = 60 / rng.uniform(80, 130); c = 0       # wanders, and rests on the home note
                while at < 30:
                    d = float(rng.choice([.5, .5, .5, 1, 1, .25])) * beat
                    if c % 12 == 11: i = min(home, key=lambda q: abs(q - i)); d = 1.5 * beat
                    t.note(ns[i], at, d, rng.uniform(.6, 1)); t.lab.append((at, at + d, 'note', ns[i])); at += d; c += 1; i = int(np.clip(i + rng.choice([-2, -1, -1, 1, 1, 2]), 0, len(ns) - 1))
                n = 'melodies.%s.%s%02d' % (name, mode, k); t.save(n); keys[n] = key_name(k, mode)
        for n, (key, chords) in SONGS.items(): t = Tape(g, 60, rng); song(t, chords.split(), 30, 120); t.save('songs.%s.%s' % (name, n)); keys['songs.%s.%s' % (name, n)] = key
        print(name, flush=True)
    (WORK / 'keys.json').write_text(json.dumps(keys))

# ---- the judge ----

def gx(path, *opt): return subprocess.run([GX, 'listen', '--in', str(path), *opt], capture_output=True, text=True, check=True).stdout.splitlines()
def pool(fn, items):
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as ex: return list(ex.map(fn, items))

def judge(want, kind, heard):
    if heard in '.-': return 'silent'
    what, heard = heard.split(' ', 1)
    if kind == 'note': return 'right' if what == 'note' and heard == SHARP[want % 12] + str(want // 12 - 1) else 'wrong'
    if what != 'chord': return 'one or two notes'
    (r, k), (hr, hk) = parse(want), parse(heard)
    if (r, k) == (hr, hk): return 'right'
    return 'plainer or richer' if r == hr and (set(TONES[k]) <= set(TONES[hk]) or set(TONES[hk]) <= set(TONES[k])) else 'wrong'

def cmd_run(_):
    for group in ('notes', 'melodies', 'chords', 'progressions', 'arpeggios'):
        for name in GUITARS:
            files = sorted(SET.glob('%s.%s.*.wav' % (group, name))); frames = pool(lambda f: [(float(l.split(' ', 2)[1]), l.split(' ', 2)[2]) for l in gx(f, '--frames')], files); tally = collections.Counter(); soon = []; items = 0
            for f, fr in zip(files, frames):
                for a, b, kind, want in json.loads(f.with_suffix('.json').read_text()):
                    seg = [(t - a, judge(want, kind, h)) for t, h in fr if a < t <= b]; items += 1; first = next((t for t, j in seg if j == 'right'), None)
                    if first: soon.append(first)
                    tally.update(j for t, j in seg if t > (.25 if kind != 'arpeggio' else .2 + .5 * (b - a)))       # an arpeggio is a chord once its notes have been played
            n = sum(tally.values()); print('%-13s%-9s' % (group, name), '  '.join('%s %.1f %%' % (k, 100 * tally[k] / n) for k in ('right', 'plainer or richer', 'one or two notes', 'silent', 'wrong') if tally[k]),
                                           ' | first right after %.0f ms, 9 of 10 within %.0f ms, %d of %d never' % (1000 * np.median(soon), 1000 * np.percentile(soon, 90), items - len(soon), items), flush=True)
    keys = json.loads((WORK / 'keys.json').read_text())
    for group in ('progressions', 'melodies'):
        names = [n for n in keys if n.startswith(group)]; res = pool(lambda n: key_of(gx(SET / (n + '.wav'))), names); c = collections.Counter(relation(r[0], keys[n]) for n, r in zip(names, res))
        print('key,', group, dict(c), ' shown after %.0f s' % np.median([r[1] for r in res if r[1]]))

def key_of(lines):
    """The key on show at the end, when the first was shown, the likeliest four."""
    ks = [re.match(r'K ([\d.]+) (.*) ([\d.]+)$', l) for l in lines if l[0] == 'K']; return ks[-1][2] if ks else None, float(ks[0][1]) if ks else None, lines[-1][8:]

def relation(got, want):
    if got is None: return 'undecided'
    (a, m), (b, w) = got.split(), want.split(); d = (PC.get(a, 1) - PC.get(b, 1)) % 12
    return 'right' if got == want else 'relative' if m != w and d == (9 if w == 'major' else 3) else 'parallel' if d == 0 else 'a fifth off' if m == w and d in (5, 7) else 'wrong'

def cmd_songs(_):
    keys = json.loads((WORK / 'keys.json').read_text())
    print('the songs\' chords on the sampled guitars')
    for n, (want, chords) in SONGS.items():
        res = [key_of(gx(SET / ('songs.%s.%s.wav' % (g, n)))) for g in GUITARS]; print('  %-20s %-9s %-24s' % (n, want, chords), '  '.join('%s (%s, %.0f s)' % (r[0], relation(r[0], want), r[1] or 0) for r in res))
    ids = dict(l.split('\t')[:2] for l in (ROOT / 'scripts' / 'reference' / 'tracks.tsv').read_text(encoding='utf-8').splitlines() if '\t' in l and l[0] != '#')
    print('the guitar in the recordings, 30 seconds each')
    for n, want in RECORDINGS.items():
        p = REF / 'stems' / 'htdemucs_6s' / ids[n].strip() / 'guitar.wav'
        if p.exists(): r = key_of(gx(p)); print('  %-20s %-9s %-10s %s   likeliest: %s' % (n, want, r[0], relation(r[0], want), r[2]))

if __name__ == '__main__':
    cmds = {k[4:]: v for k, v in globals().items() if k.startswith('cmd_')}
    if len(sys.argv) < 2 or sys.argv[1] not in cmds: sys.exit(__doc__)
    cmds[sys.argv[1]](sys.argv[2:])
