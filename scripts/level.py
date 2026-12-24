#!/usr/bin/env python3
"""Loudness-level the factory patches.

Runs `gx level`, which renders every patch (and scene B) on the reference phrase, and rewrites the
"level" / "levelB" fields in patches/factory.json so each patch lands on the target loudness.
Scene B keeps whatever lift over scene A the patch was designed with ("lift" in BOOST, dB).

    python3 scripts/level.py [path/to/gx] [--check]
"""
import json, re, subprocess, sys, pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
FILE = ROOT / 'patches' / 'factory.json'
TARGET = -18.0
BOOST = 2.5          # scene B of an A/B patch is the loud part of the song: this much above A

def measure(gx):
    out = subprocess.run([gx, 'level', '--target', str(TARGET), '--bank', str(FILE)], capture_output=True, text=True, check=True).stdout
    rows = {}
    for line in out.splitlines():
        if line.startswith('#') or not line.strip():
            continue
        name, scene, cur, lufs, peak = line.split('\t')[:5]
        rows[(name, scene)] = (float(cur), float(lufs), float(peak))
    return rows

def set_field(block, key, value):
    """Sets the patch's own trim. Modules have "level" parameters too, so the patch field is
    recognised by its place: directly after "bank"."""
    text = ('%.1f' % value).rstrip('0').rstrip('.') if value % 1 else '%d' % value
    if key == 'level':
        if re.search(r'"bank":\s*"[^"]*",\s*"level":', block):
            return re.sub(r'("bank":\s*"[^"]*",\s*"level":\s*)-?[\d.]+', lambda m: m.group(1) + text, block, count=1)
        return re.sub(r'("bank":\s*"[^"]*",)', lambda m: m.group(1) + ' "level": %s,' % text, block, count=1)
    if re.search(r'"%s":' % key, block):
        return re.sub(r'("%s":\s*)-?[\d.]+' % key, lambda m: m.group(1) + text, block, count=1)
    return re.sub(r'("level":\s*-?[\d.]+,)', lambda m: m.group(1) + ' "%s": %s,' % (key, text), block, count=1)

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    gx = args[0] if args else str(ROOT / 'build-dsp' / 'tools' / 'gx')
    check = '--check' in sys.argv
    rows = measure(gx)
    text = FILE.read_text(encoding='utf-8')
    worst = 0.0
    def fix(m):
        nonlocal worst
        block = m.group(0)
        name = json.loads(re.search(r'"name":\s*("(?:[^"\\]|\\.)*")', block).group(1))
        cur, lufs, _ = rows[(name, 'a')]
        want = round((cur + TARGET - lufs) * 2) / 2
        worst = max(worst, abs(lufs - TARGET))
        block = set_field(block, 'level', want)
        if (name, 'b') in rows:
            curb, lufsb, _ = rows[(name, 'b')]
            wantb = round((curb + TARGET + BOOST - lufsb) * 2) / 2
            worst = max(worst, abs(lufsb - TARGET - BOOST))
            block = set_field(block, 'levelB', wantb)
        return block
    # one patch = from its "name" up to the next patch's opening brace
    new = re.sub(r'\{ "name":.*?(?=\n\{ "name"|\n\n//|\n\] \})', fix, text, flags=re.S)
    print('largest distance from target before this run: %.1f dB' % worst)
    if check:
        sys.exit(0 if worst <= 1.0 else 1)
    FILE.write_text(new, encoding='utf-8')

if __name__ == '__main__':
    main()
