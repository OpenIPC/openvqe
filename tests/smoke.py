#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""smoke.py ENGINE [--expect noise=DB|echo=DB|same] [--rate HZ] [--set k=v]...
Runs one engine on made-up audio; standard library only. OVQ_RUN prefixes the
command, e.g. OVQ_RUN="qemu-arm"."""
import argparse, array, json, math, os, random, shlex, subprocess, sys, tempfile, wave
p = argparse.ArgumentParser(); p.add_argument('engine'); p.add_argument('--expect'); p.add_argument('--rate', type=int, default=16000)
p.add_argument('--set', action='append', default=[]); a = p.parse_args()
r, R = random.Random(1), a.rate; n = R * 8
def put(f, x):
    with wave.open(f, 'wb') as w: w.setparams((1, 2, R, 0, 'NONE', '')); w.writeframes(array.array('h', [int(max(-32768, min(32767, v))) for v in x]).tobytes())
def get(f):
    with wave.open(f) as w: return array.array('h', w.readframes(w.getnframes()))
db = lambda x: 10 * math.log10(sum(v * v for v in x) / len(x) + 1e-9)
kind, _, want = (a.expect or 'same').partition('=')
noise = [r.gauss(0, 400) for _ in range(n)]
# far-end "speech": noise bursts that come and go at random
far, g = [], 0.0
for i in range(n):
    if i % (R // 10) == 0: t = r.choice((0, 0.3, 1, 1))
    g += (t - g) * 0.002; far.append(r.gauss(0, 3000) * g)
d = R // 50
near = [0.4 * (far[i - d] if i >= d else 0) + 0.2 * (far[i - d - 30] if i >= d + 30 else 0) + noise[i] * 0.02 for i in range(n)] if kind == 'echo' else noise
with tempfile.TemporaryDirectory() as t:
    f = [os.path.join(t, x) for x in ('n.wav', 'f.wav', 'o.wav', 's.json')]
    put(f[0], near); put(f[1], far)
    cmd = shlex.split(os.environ.get('OVQ_RUN', '')) + [a.engine, '--near', f[0], '--out', f[2], '--stats', f[3]]
    if kind == 'echo': cmd += ['--far', f[1]]
    for s in a.set: cmd += ['--set', s]
    subprocess.run(cmd, check=True); out, src, st = get(f[2]), get(f[0]), json.load(open(f[3]))
assert len(out) == len(src), 'length changed'
assert st['rate'] == R and st['frame'] > 0, st
if kind == 'same': sys.exit(out != src and 'output differs')
drop = db(src[n // 2:]) - db(out[n // 2:])
print(f'{kind} down {drop:.1f} dB, asked for {want}')
sys.exit(drop < float(want))
