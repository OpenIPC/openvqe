#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Do the scores rank outputs whose order is known? Exits 1 if one does not.

Damages the test cases in known ways and scores the results with the same
code the engines are scored with. Needs work/cases (run bench.py once)."""
import concurrent.futures as cf, os, sys, tempfile
import numpy as np
from scipy.signal import butter, sosfilt
import bench as B

def frames(x):
    return np.pad(x, (0, -len(x) % 320)).reshape(-1, 320)

def gate(x):
    """A crude noise gate: 20 ms frames under the median level are cut."""
    f = frames(x); e = (f ** 2).mean(1)
    return (f * (e > np.median(e))[:, None]).ravel()[:len(x)]

def drop(x):
    f = frames(x); f[::5] = 0
    return f.ravel()[:len(x)]

def ns_outputs(near, ref):
    v = near - ref
    return {'clean': ref, 'half': ref + v * 10 ** (-10 / 20), 'late': np.concatenate([np.zeros(640), ref + v * 10 ** (-10 / 20)])[:len(ref)],
            'noisy': near, 'louder-noise': ref + 2 * v, 'lowpass': sosfilt(butter(6, 800, fs=B.FS, output='sos'), near),
            'dropouts': drop(near), 'clipped': np.clip(near, -.02, .02), 'gate': gate(near), 'mute': near * 0}

def score(a):
    c, kind, x = a
    with tempfile.TemporaryDirectory() as d:
        p = B.pathlib.Path(d) / 'o.wav'; B.save(p, x, B.FS)
        return c['task'], c.get('tag', ''), kind, (B.score_ns if c['task'] == 'ns' else B.score_aec)(c, p)

def main():
    jobs = []
    for c in B.prepare('tune', 8):
        if c['task'] == 'ns' and c['cond'] == 'snr5' and c['rate'] == B.FS:
            jobs += [(c, k, x) for k, x in ns_outputs(B.load(c['near']), B.load(c['ref'])).items()]
        if c['cond'] == 'mix-ser0':
            m, r = B.load(c['near']), B.load(c['ref'])
            jobs += [(c, k, x) for k, x in {'clean': r, 'half': r + (m - r) * .3, 'as-is': m, 'dropouts': drop(m), 'mute': m * 0}.items()]
        if c['task'] == 'aec' and c['cond'].endswith('-raw'):
            m = B.load(c['near'])
            o = {'as-is': m, 'mute': m * 0, 'less-20dB': m * .1, 'dropouts': drop(m)}
            jobs += [(c, k, x) for k, x in o.items()]
    with cf.ProcessPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as ex: got = list(ex.map(score, jobs))
    mean = lambda t, tag, k, m: float(np.mean([r[m] for a, b, c, r in got if (a, b, c) == (t, tag, k)]))
    bad = 0
    def order(t, tag, m, *kinds):
        nonlocal bad
        v = [mean(t, tag, k, m) for k in kinds]; ok = all(x > y for x, y in zip(v, v[1:])); bad += not ok
        print('ok  ' if ok else 'FAIL', t, tag, m, ' > '.join(f'{k} {x:.2f}' for k, x in zip(kinds, v)))
    for m in ('ovrl', 'bak', 'pesq', 'estoi', 'sisdr'): order('ns', '', m, 'clean', 'half', 'noisy', 'louder-noise')
    for m in ('pesq', 'estoi', 'sisdr'): order('ns', '', m, 'late', 'noisy')
    for k in ('lowpass', 'dropouts', 'clipped', 'gate', 'mute'):
        for m in ('sig', 'estoi'): order('ns', '', m, 'noisy', k)
        order('ns', '', 'ovrl', 'half', k)
    order('aec', 'st', 'echo_mos', 'less-20dB', 'as-is'); order('aec', 'st', 'erle', 'less-20dB', 'as-is')
    order('aec', 'dt', 'deg_mos', 'as-is', 'dropouts'); order('aec', 'nst', 'deg_mos', 'as-is', 'dropouts')
    # AECMOS rates a muted double talk ABOVE the untouched one, so its
    # deg_mos cannot be read alone; lost speech is judged on these instead.
    for m in ('sisdr', 'estoi'): order('aec', 'mix', m, 'clean', 'half', 'as-is', 'dropouts', 'mute')
    print('note aec dt deg_mos: as-is %.2f, mute %.2f' % (mean('aec', 'dt', 'as-is', 'deg_mos'), mean('aec', 'dt', 'mute', 'deg_mos')))
    print(f'{bad} wrong'); return bad > 0

if __name__ == '__main__': sys.exit(main())
