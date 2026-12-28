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
VAL = ('ovrl', 'sig', 'bak', 'pesq', 'estoi', 'sisdr', 'delay_ms', 'echo_mos', 'deg_mos', 'erle', 'rumble_db', 'speech_db', 'level', 'clipped', 'room_db', 'erle_2', 'erle_4', 'erle_8', 'kept', 'click_db')
SIZES = {'openvqe': '**OpenVQE**, all of it', 'openvqe-fixed': '**OpenVQE**, fixed point, all of it', 'speexdsp-fixed': 'SpeexDSP, fixed point, noise and echo', 'speexdsp-float': 'SpeexDSP, float, noise and echo',
         'webrtc': 'WebRTC NS, NSX, AEC and AECM', 'rnnoise01': 'RNNoise 0.1.1', 'gtcrn': 'GTCRN, 16-bit C', 'hisi-noise': 'HiSilicon Hi3516EV200, noise', 'hisi-echo': 'HiSilicon Hi3516EV200, echo', 'hisi-cv610-talkv2': 'HiSilicon Hi3516CV610 TalkVQE V2, whole library',
         'axera': 'Axera, whole library', 'goke-talkv2': 'Goke, whole library', 'rockchip-3a': 'Rockchip 3A, whole library'}
# mean over a condition; one clip may move by more
TOL = {'ovrl': .03, 'sig': .03, 'bak': .03, 'pesq': .03, 'estoi': .005, 'sisdr': .2, 'delay_ms': 1, 'echo_mos': .1, 'deg_mos': .1, 'erle': .3, 'rumble_db': .1, 'speech_db': .05, 'level': .2, 'clipped': .01, 'room_db': .3, 'erle_2': .3, 'erle_4': .3, 'erle_8': .3, 'kept': .1, 'click_db': 1.5}

def load():
    if not SCORES.exists(): return {}
    return {tuple(r[k] for k in KEY): {k: float(r[k]) for k in VAL if r.get(k)} for r in csv.DictReader(SCORES.open())}

def rows(files):
    for f in files:
        for r in json.load(open(f)):
            if not r.get('unsupported'): yield tuple(str(r[k]) for k in KEY), {k: float(r[k]) for k in VAL if k in r}

def means(s):
    d = collections.defaultdict(list)
    for k, v in s.items(): d[k[:4]].append(v)
    return {k: {m: float(np.mean([x[m] for x in v if m in x])) for m in dict.fromkeys(m for x in v for m in x)} for k, v in d.items()}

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
    ck = ['| Engine | soft: quieter by | ESTOI | DNSMOS | loud: quieter by | ESTOI | DNSMOS |', '|---' * 7 + '|']
    for e in names:
        q = [m.get((e, 'click', c, '16000')) for c in ('soft', 'loud')]
        if all(q): ck.append(f'| {label(e)} | ' + ' | '.join((f'{x["click_db"]:.1f} dB'.replace('-0.0', '0.0') if 'click_db' in x else '–') + f' | {x["estoi"]:.2f} | {x["ovrl"]:.2f}' for x in q) + ' |')
    t['clicks'] = ck
    ec = ['| Engine | removed, raw | removed, aligned | echo rating, raw | aligned | talker ESTOI, 0 dB | 10 dB |', '|---' * 7 + '|']
    for e in names:
        g = lambda c, k: m[(e, 'aec', c, '16000')][k]
        if (e, 'aec', 'st-raw', '16000') in m:
            ec.append(f'| {label(e)} | {g("st-raw", "erle"):.1f} dB | {g("st-aligned", "erle"):.1f} dB | {g("st-raw", "echo_mos"):.2f} | {g("st-aligned", "echo_mos"):.2f} | {g("mix-ser0", "estoi"):.2f} | {g("mix-ser10", "estoi"):.2f} |')
    t['noise'], t['echo'] = ns, ec
    hp = ['| Engine | 20–80 Hz | 300–1000 Hz |', '|---|---|---|']
    lv = ['| Engine | −46 | −36 | −26 | −16 | after a shout | room brought up, at −26 | ESTOI, at −26 |', '|---' * 8 + '|']
    for e in names:
        if q := m.get((e, 'hpf', 'rumble', '16000')): hp.append(f'| {label(e)} | {q["rumble_db"]:.1f} dB | {q["speech_db"] + 0:.1f} dB |'.replace('-0.0', '0.0'))
        if (e, 'agc', 'in-26', '16000') in m:
            q = [m[e, 'agc', c, '16000'] for c in ('in-46', 'in-36', 'in-26', 'in-16', 'shout')]
            lv.append(f'| {label(e)} | ' + ' | '.join(f'{x["level"]:.1f}' for x in q) + f' | {q[2]["room_db"]:.1f} dB | {q[2]["estoi"]:.2f} |')
    t['highpass'], t['level'] = hp, lv
    st = ['| Engine | removed, 0–2 s | 2–4 s | 4–8 s | 4–8 s, delay unknown | talker from the start, 0 dB | 10 dB | after turns |', '|---' * 8 + '|']
    dr = ['| Engine | removed, no drift | +200 ppm | −200 ppm | talker, no drift | +200 ppm | −200 ppm |', '|---' * 7 + '|']
    for e in names:
        if q := m.get((e, 'start', 'echo', '16000')):
            t3 = [m[e, 'start', c, '16000'] for c in ('talk-ser0', 'talk-ser10', 'turns')]
            st.append(f'| {label(e)} | ' + ' | '.join(f'{q[k]:.1f} dB' for k in ('erle_2', 'erle_4', 'erle_8')) + f' | {m[e, "start", "echo-raw", "16000"]["erle_8"]:.1f} dB | ' + ' | '.join(f'{x["estoi"]:.2f}, {x["kept"]:.1f} dB' for x in t3) + ' |')
        if (e, 'drift', 'ppm0', '16000') in m:
            q = [m[e, 'drift', c, '16000'] for c in ('ppm0', 'ppm+200', 'ppm-200')]
            dr.append(f'| {label(e)} | ' + ' | '.join(f'{x["erle"]:.1f} dB' for x in q) + ' | ' + ' | '.join(f'{x["estoi"]:.2f}' for x in q) + ' |')
    t['start'], t['drift'] = st, dr
    if CPU.exists():
        d = collections.defaultdict(list)
        for r in csv.DictReader(CPU.open()): d[r['task'], r['engine'], r['chip'], r['rate']].append(float(r['cpu_pct']))
        chips = list(dict.fromkeys(k[2] for k in d))
        for task in ('ns', 'aec', 'agc'):
            o = ['| Engine | ' + ' | '.join(chips) + ' |', '|---' * (len(chips) + 1) + '|']
            for e in names:
                if any(k[0] == task and k[1] == e for k in d):
                    o.append(f'| {label(e)} | ' + ' | '.join(f'{np.median(d[task, e, c, "16000"]):.1f} %' if (task, e, c, '16000') in d else '' for c in chips) + ' |')
            t['cpu-' + task] = o
    w = collections.defaultdict(dict)
    for r in csv.DictReader(open(ROOT / 'results/wer.csv')): w[r['engine'], r['cond']][r['clip']] = (int(r['words']), int(r['errors']))
    rng = np.random.default_rng(0)
    def lost(e, c):
        a = np.array([w[e, c][k] + (w[e, c][k][1] - w['passthrough', c][k][1],) for k in sorted(w[e, c])])
        x = a[rng.integers(0, len(a), (4000, len(a)))].sum(1); lo, hi = np.percentile(100 * x[:, 2] / x[:, 0], [2.5, 97.5])
        return f'{100 * a[:, 1].sum() / a[:, 0].sum():.1f} %' + ('' if e == 'passthrough' else f' ({lo:+.1f} to {hi:+.1f})')
    o = ['| Engine | 5 dB | −5 dB |', '|---|---|---|']
    for e in names:
        if (e, 'snr5') in w: o.append(f'| {label(e)} | {lost(e, "snr5")} | {lost(e, "snr-5")} |')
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
