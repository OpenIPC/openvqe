#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""How the `dev` clips were chosen: at random with a fixed seed, among those not
in `tune` or `test`. Chooses again and fails if bench/dataset.tsv differs."""
import json, pathlib, random, sys, urllib.request
ROWS = [l.rstrip('\n').split('\t') for l in open(pathlib.Path(__file__).parent / 'dataset.tsv') if not l.startswith('#')]
DEV = {r[1]: r[4] for r in ROWS if '/dev/' in r[1]}; ROWS = [r for r in ROWS if '/dev/' not in r[1]]
def tree(repo, sha, path):
    get = lambda s: json.load(urllib.request.urlopen(f'https://api.github.com/repos/{repo}/git/trees/{s}'))
    for p in path.split('/'): sha = [x['sha'] for x in get(sha)['tree'] if x['path'] == p][0]
    t = get(sha); assert not t['truncated']
    return sorted(x['path'] for x in t['tree'])
rnd, new = random.Random(20261227), {}
aec = [r for r in ROWS if r[1].startswith('aec/')]
ids = {r[4].split('/')[-1].split('_farend')[0].split('_double')[0].split('_near')[0] for r in aec}
for kind, n in (('farend-singletalk', 24), ('doubletalk', 12)):
    d = 'datasets/test_set_icassp2022/' + kind
    fs = [f for f in tree(aec[0][2], aec[0][3], d) if f.endswith('_mic.wav') and f.split('_' + kind)[0] not in ids]
    for i, f in enumerate(rnd.sample(fs, n)):
        ids.add(f.split('_' + kind)[0])
        for s in ('mic', 'lpb'): new[f'aec/dev/{kind}_{i:02}_{s}.wav'] = f'{d}/' + f.replace('_mic.wav', f'_{s}.wav')
dns = [r for r in ROWS if r[1].startswith('dns/')]; key = lambda f: f.rsplit('fileid_', 1)[1].split('.')[0]
used, side = {key(r[4]) for r in dns}, {}
for s in ('clean', 'noisy'):
    r = [r for r in dns if r[1].endswith(f'_{s}.wav')][0]; d = r[4].rsplit('/', 1)[0]
    side[s] = {key(f): f'{d}/{f}' for f in tree(r[2], r[3], d) if 'fileid_' in f}
for i, k in enumerate(rnd.sample(sorted(k for k in side['clean'] if k in side['noisy'] and k not in used), 24)):
    for s in side: new[f'dns/dev/{i:02}_{s}.wav'] = side[s][k]
bad = [k for k in DEV.keys() | new.keys() if DEV.get(k) != new.get(k)]
sys.exit(f'{len(bad)} differ: {bad[:3]}' if bad else print(f'{len(new)} files, the same choice'))
