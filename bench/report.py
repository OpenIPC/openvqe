#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""report.py                     rewrite the tables in docs/results.md from results/
report.py --check               fail if the page is not what results/ gives
report.py --add r.json...       put bench.py output into results/scores.csv
report.py --verify r.json...    fail if bench.py output differs from it

A verified score may differ by the tolerance below: another compiler or
another onnxruntime rounds differently."""
import collections, csv, json, pathlib, sys
import numpy as np
ROOT = pathlib.Path(__file__).resolve().parent.parent
SCORES, CPU, PAGE = ROOT / 'results/scores.csv', ROOT / 'results/cpu.csv', ROOT / 'docs/results.md'
KEY = ('engine', 'task', 'cond', 'rate', 'clip')
VAL = ('ovrl', 'sig', 'bak', 'pesq', 'estoi', 'sisdr', 'delay_ms', 'echo_mos', 'deg_mos', 'erle')
SIZES = {'openvqe': '**OpenVQE**, noise and echo', 'speexdsp-fixed': 'SpeexDSP, fixed point, noise and echo', 'speexdsp-float': 'SpeexDSP, float, noise and echo',
         'webrtc': 'WebRTC NS, NSX, AEC and AECM', 'rnnoise01': 'RNNoise 0.1.1', 'hisi-noise': 'HiSilicon, noise', 'hisi-echo': 'HiSilicon, echo',
         'axera': 'Axera, whole library', 'goke-talkv2': 'Goke, whole library', 'rockchip-3a': 'Rockchip 3A, whole library'}
# mean over a condition; one clip may move by more
TOL = {'ovrl': .03, 'sig': .03, 'bak': .03, 'pesq': .03, 'estoi': .005, 'sisdr': .2, 'delay_ms': 1, 'echo_mos': .1, 'deg_mos': .1, 'erle': .3}

def load():
    if not SCORES.exists(): return {}
    return {tuple(r[k] for k in KEY): {k: float(r[k]) for k in VAL if r[k]} for r in csv.DictReader(SCORES.open())}

def rows(files):
    for f in files:
        for r in json.load(open(f)):
            if not r.get('unsupported'): yield tuple(str(r[k]) for k in KEY), {k: float(r[k]) for k in VAL if k in r}

def means(s):
    d = collections.defaultdict(list)
    for k, v in s.items(): d[k[:4]].append(v)
    return {k: {m: float(np.mean([x[m] for x in v])) for m in v[0]} for k, v in d.items()}

def add(files):
    names = json.load(open(ROOT / 'results/engines.json')); s = load()
    new = {k: v for k, v in rows(files) if k[0] in names}
    gone = {(k[0], k[1]) for k in new}
    s = {k: v for k, v in s.items() if (k[0], k[1]) not in gone} | new
    with SCORES.open('w', newline='') as f:
        w = csv.writer(f, lineterminator='\n'); w.writerow(KEY + VAL)
        for k in sorted(s): w.writerow(k + tuple(f'{s[k][m]:.4f}'.rstrip('0').rstrip('.') if m in s[k] else '' for m in VAL))

def verify(files):
    new = dict(rows(files)); old = load(); bad = 0
    missing = [k for k in new if k not in old]
    if missing: sys.exit(f'not in results/scores.csv: {missing[0]} and {len(missing) - 1} more')
    a, b = means(new), means({k: old[k] for k in new})
    for k in a:
        for m in a[k]:
            d = a[k][m] - b[k][m]
            if abs(d) > TOL[m]: bad += 1; print(f'{" ".join(k)} {m}: {a[k][m]:.3f}, published {b[k][m]:.3f}')
    print(f'{len(new)} clips, {len(a)} conditions: {bad} means outside tolerance')
    return bad

def tables():
    m = means(load()); names = json.load(open(ROOT / 'results/engines.json')); t = {}
    def label(e): return names[e]['label']
    ns = ['| Engine | −5 dB | 5 dB | 15 dB | quiet talker |', '|---' * 5 + '|']
    for e in names:
        q = [m.get((e, 'ns', c, '16000')) for c in ('snr-5', 'snr5', 'snr15', 'quiet')]
        if all(q): ns.append(f'| {label(e)} | ' + ' | '.join(f'{x["ovrl"]:.2f} / {x["estoi"]:.2f}' for x in q) + ' |')
    ec = ['| Engine | removed, raw | removed, aligned | echo rating, raw | aligned | talker ESTOI, 0 dB | 10 dB |', '|---' * 7 + '|']
    for e in names:
        g = lambda c, k: m[(e, 'aec', c, '16000')][k]
        if (e, 'aec', 'st-raw', '16000') in m:
            ec.append(f'| {label(e)} | {g("st-raw", "erle"):.1f} dB | {g("st-aligned", "erle"):.1f} dB | {g("st-raw", "echo_mos"):.2f} | {g("st-aligned", "echo_mos"):.2f} | {g("mix-ser0", "estoi"):.2f} | {g("mix-ser10", "estoi"):.2f} |')
    t['noise'], t['echo'] = ns, ec
    if CPU.exists():
        d = collections.defaultdict(list)
        for r in csv.DictReader(CPU.open()): d[r['task'], r['engine'], r['chip'], r['rate']].append(float(r['cpu_pct']))
        chips = list(dict.fromkeys(k[2] for k in d))
        for task in ('ns', 'aec'):
            o = ['| Engine | ' + ' | '.join(chips) + ' |', '|---' * (len(chips) + 1) + '|']
            for e in names:
                if any(k[0] == task and k[1] == e for k in d):
                    o.append(f'| {label(e)} | ' + ' | '.join(f'{np.median(d[task, e, c, "16000"]):.1f} %' if (task, e, c, '16000') in d else '' for c in chips) + ' |')
            t['cpu-' + task] = o
    o = ['| Engine | 5 dB | −5 dB |', '|---|---|---|']; w = {(r['engine'], r['cond']): r['wer_pct'] for r in csv.DictReader(open(ROOT / 'results/wer.csv'))}
    for e in names:
        if (e, 'snr5') in w: o.append(f'| {label(e)} | {w[e, "snr5"]} % | {w[e, "snr-5"]} % |')
    t['words'] = o
    o = ['| What | Code and constants | In a compressed image |', '|---|---|---|']
    for r in csv.DictReader(open(ROOT / 'results/size.csv')): o.append(f'| {SIZES[r["engine"]]} | {int(r["code_bytes"]) / 1000:.0f} KB | {int(r["squashfs_bytes"]) / 1000:.0f} KB |')
    t['size'] = o
    o = ['| Engine | What was run | Where | Settings |', '|---' * 4 + '|']
    for e, n in names.items(): o.append(f'| {n["label"]} | {n["what"]} | {n["where"]} | {n.get("set", "defaults")} |')
    t['engines'] = o
    return t

def page():
    s = PAGE.read_text()
    for k, v in tables().items():
        a, b = f'<!-- {k} -->\n', f'<!-- /{k} -->'
        if a not in s: sys.exit(f'docs/results.md has no {a.strip()}')
        s = s[:s.index(a) + len(a)] + '\n'.join(v) + '\n' + s[s.index(b):]
    return s

if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['--add']: add(a[1:])
    elif a[:1] == ['--verify']: sys.exit(verify(a[1:]) > 0)
    elif a == ['--check']: sys.exit('docs/results.md is out of date: run bench/report.py' if page() != PAGE.read_text() else 0)
    elif not a: PAGE.write_text(page())
    else: sys.exit(__doc__)
