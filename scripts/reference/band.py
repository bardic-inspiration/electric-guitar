#!/usr/bin/env python3
"""Measure how a rhythm section plays: what docs/band.md reports for the reference recordings.

    band.py feel  NAME ...     tempo, where kick, snare and cymbals fall in the bar, lateness, how busy the bass is
    band.py hits  NAME ...     the median kick, snare and hi-hat: level per octave band over time, and decay
    band.py bands NAME ...     octave spectrum of the drums and of the bass

NAME is (part of) a patch name in tracks.tsv; its stems come from `reference.py fetch` and `split`.
A folder with drums.wav and bass.wav works too, which is how the synthesised band was compared:
gx band --style Garage --only drums --out x/drums.wav. Needs numpy, scipy and soundfile.
"""
import os, pathlib, sys
import numpy as np, soundfile as sf
from scipy.signal import butter, find_peaks, sosfilt

ROOT = pathlib.Path(__file__).resolve().parents[2]
STEMS = pathlib.Path(os.environ.get('GX_REF', ROOT / 'ref')) / 'stems' / 'htdemucs_6s'
OCTAVES = [31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 14000]
FRAMES = [0, 6, 15, 30, 60, 100, 150, 250]       # ms after the hit
HOP = 128
# the tempo finder lands on half or two thirds of a fast song; these were settled by the grid that fits best
TEMPO = {"Friday I'm in Love": 136, 'Plug in Baby': 136, 'Regret': 129.6, 'Reptilia': 158, 'Weird Fishes': 153, 'Souvenirs': 128, 'Kool Thing': 157, 'Just Like Heaven': 151, '12:51': 145}


def find(name):
    if pathlib.Path(name).is_dir(): return name, pathlib.Path(name)
    for line in (pathlib.Path(__file__).parent / 'tracks.tsv').read_text(encoding='utf-8').splitlines():
        if '\t' in line and not line.startswith('#') and name.lower() in line.split('\t')[0].lower(): return line.split('\t')[0], STEMS / line.split('\t')[1]
    sys.exit('no track called ' + name)

def load(folder, stem):
    x, sr = sf.read(str(folder / (stem + '.wav')), always_2d=True)
    return x.mean(1), sr

def band(x, sr, lo, hi):
    if lo: x = sosfilt(butter(4, lo, 'highpass', fs=sr, output='sos'), x)
    if hi: x = sosfilt(butter(4, hi, 'lowpass', fs=sr, output='sos'), x)
    return x

def level(x):
    n = len(x) // HOP
    return np.sqrt((x[:n * HOP].reshape(n, HOP) ** 2).mean(1) + 1e-12)

def attacks(e):                                  # rises of level, weighted by where they get to
    l = np.log10(e + 1e-4 * e.max() + 1e-9)
    return np.concatenate([np.zeros(4), np.maximum(0, l[4:] - l[:-4])]) * np.concatenate([e[4:], np.zeros(4)]) / e.max()

def tempo(f, rate):
    f = f - f.mean()
    ac = np.correlate(f, f, 'full')[len(f) - 1:]
    def score(bpm):
        s = 0
        for beats, w in ((1, 1), (2, 1), (4, 1), (0.5, 0.5), (8, 0.6)):
            i = 60 / bpm * rate * beats; k = int(i)
            s += w * (ac[k] * (1 - i + k) + ac[k + 1] * (i - k)) / (1 - i / len(f))
        return s
    return max(np.arange(60, 200, 0.1), key=score)

def grid(f, rate, bpm):                          # tempo to a hundredth and the phase that puts most attacks on sixteenths
    best = (-1, bpm, 0)
    for b in np.arange(bpm - 1, bpm + 1, 0.02):
        step = 15 / b * rate; at = step * np.arange(int(len(f) / step) - 1)
        for ph in np.arange(0, step):
            i = (ph + at).astype(int); s = f[i].sum() + 0.5 * f[np.minimum(i + 1, len(f) - 1)].sum()
            if s > best[0]: best = (s, b, ph)
    return best[1:]

def octaves(x, sr): return np.array([sosfilt(butter(3, [c / 2 ** .5, min(c * 2 ** .5, sr * .49)], 'bandpass', fs=sr, output='sos'), x) for c in OCTAVES])
def heads(): return ' '.join('%5s' % ('%g' % c if c < 1000 else '%gk' % (c / 1000)) for c in OCTAVES)

def feel(name, folder):
    d, sr = load(folder, 'drums'); b, _ = load(folder, 'bass')
    rate = sr / HOP
    K, S, H = (attacks(level(band(d, sr, *r))) for r in ((None, 110), (180, 2500), (7000, None)))
    A = K / K.max() + S / S.max() + H / H.max()
    bpm, ph = grid(A, rate, TEMPO.get(name) or tempo(A, rate))
    step = 15 / bpm * rate; n = int((len(A) - ph) / step) - 1
    def steps(f): return np.array([f[max(0, int(ph + i * step - step * .35)):int(ph + i * step + step * .35) + 1].max() for i in range(n)])
    k, s, h = steps(K), steps(S), steps(H)
    def bar(x, r): x = x[r:]; return x[:len(x) // 16 * 16].reshape(-1, 16)
    def fit(r):                                  # the bar line: kick on one, snare on two and four
        kk, ss = bar(k, r).mean(0) / k.mean() / 16, bar(s, r).mean(0) / s.mean() / 16
        return ss[4] + ss[12] - .7 * (kk[4] + kk[12]) + kk[0] - .3 * (ss[0] + ss[8])
    r = max(range(16), key=fit)
    print('%s: %.1f BPM' % (name, bpm))
    for t, x in (('kick', k), ('snare', s), ('cymbals', h)):
        q = bar(x, r); q = (q / np.percentile(q, 97)).mean(0)
        print('  %-8s' % t + '|'.join(''.join('%d' % min(9, round(9 * v)) if v > .06 else '.' for v in q[i:i + 4]) for i in range(0, 16, 4)))
    pk, _ = find_peaks(A, height=.15 * A.max(), distance=int(step * .45))
    pos = ((pk - ph) / step - r) % 4
    late = [np.array([(p - c + 2) % 4 - 2 for p in pos if abs((p - c + 2) % 4 - 2) < .45]) * 15000 / bpm for c in range(4)]
    print('  ms off the grid: ' + '  '.join('%s %.0f (%d)' % (n, np.median(z), len(z)) if len(z) > 4 else n + ' -' for n, z in zip(('beat', 'e', '&', 'a'), late)))
    e = level(band(b, sr, None, 1500)); l = 20 * np.log10(np.convolve(e, np.ones(4) / 4, 'same') + 1e-3 * e.max())
    rise = np.maximum(0, np.concatenate([np.zeros(5), l[5:] - l[:-5]])) * (e > .1 * np.percentile(e, 98))
    notes, _ = find_peaks(rise, height=2.5, distance=int(step * .7))
    print('  bass: %.1f notes a bar, sounding %.0f %% of the time' % (len(notes) / (len(b) / sr / (240 / bpm)), 100 * (e > .12 * np.percentile(e, 95)).mean()))

def hits(name, folder):
    d, sr = load(folder, 'drums'); rate = sr / HOP
    f = [attacks(level(band(d, sr, *r))) for r in ((None, 110), (250, 2500), (7000, None))]
    A = sum(x / x.max() for x in f)
    pk, _ = find_peaks(A, height=.12 * A.max(), distance=int(.09 * rate))
    k, s, h = (np.array([x[max(0, p - 3):p + 4].max() for p in pk]) for x in f)
    k, s, h = (x / np.percentile(x, 95) for x in (k, s, h))
    gap = np.diff(np.concatenate([pk, [len(A)]])) / rate
    B = octaves(d, sr)
    print(name)
    for t, sel in (('kick', (k > .6) & (s < .35) & (gap > .15)), ('snare', (s > .6) & (k < .35) & (gap > .15)), ('hat', (h > .25) & (k < .12) & (s < .15) & (gap > .1))):
        rows = []
        for p in pk[sel]:
            a = (p - 4) * HOP; w = np.abs(d[a:a + int(.03 * sr)]); a += int(np.argmax(w > .2 * w.max())) - 20
            if a > 0 and a + .26 * sr < len(d):
                rows.append([10 * np.log10((B[:, int(a + x * sr / 1000):int(a + y * sr / 1000)] ** 2).mean(1) + 1e-12) for x, y in zip(FRAMES, FRAMES[1:])])
        if len(rows) < 4: continue
        m = np.median(np.array(rows), 0); m -= 10 * np.log10((10 ** (m[:3] / 10)).sum(1).mean())
        print('  %s, %d of them: dB against the first 30 ms\n    ms   %s' % (t, len(rows), heads()))
        for i in range(len(FRAMES) - 1): print('    %3d- ' % FRAMES[i] + ' '.join('%5.0f' % v for v in m[i]))
        mid = [(x + y) / 2 for x, y in zip(FRAMES, FRAMES[1:])]
        slope = np.polyfit(mid[1:5], m[1:5], 1)[0]
        print('    T60  ' + ' '.join('%5.2f' % (-.06 / v) if v < -.02 else '    -' for v in slope))

def bands(name, folder):
    for stem in ('drums', 'bass'):
        x, sr = load(folder, stem); p = (octaves(x, sr) ** 2).mean(1)
        print('%-20s %-6s' % (name[-20:], stem) + ' '.join('%5.0f' % v for v in 10 * np.log10(p / p.sum() + 1e-12)))

if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in ('feel', 'hits', 'bands'): sys.exit(__doc__)
    if sys.argv[1] == 'bands': print(' ' * 27 + heads())
    for a in sys.argv[2:]: globals()[sys.argv[1]](*find(a))
