#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""CPU time on a camera, from files: nothing is recorded or played.

cpu.py --chip NAME --on 'ssh root@camera' [--build DIR] [--registry r.json]
       [--engines a,b] [--dir /tmp/ovq]

Copies static builds of the engines and four 10-second clips to the camera,
runs each engine three times on them, removes what it copied, and replaces
this chip's rows for those engines in results/cpu.csv. The clips are cut from
the held-out set, so everybody times the same samples. cpu_pct is process time over the clip's
length, on one core. A registry entry may carry
  "board": {"files": [...], "cmd": "ENV=x ./binary"}
for an engine that is more than one static binary."""
import argparse, csv, io, json, os, pathlib, shlex, subprocess, sys, tarfile
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly
import bench
ROOT = bench.ROOT
FIELDS = ('chip', 'engine', 'task', 'rate', 'pass', 'cpu_pct', 'worst_frame_ms', 'max_rss_kb', 'mhz')

def clips():
    """10 s of noisy speech, and 10 s in which both ends talk."""
    d = ROOT / 'work/cpu'; d.mkdir(parents=True, exist_ok=True)
    cases = bench.prepare('test', None); s = 10 * bench.FS
    ns = np.concatenate([bench.load(c['near']) for c in cases if c['task'] == 'ns' and c['cond'] == 'snr5' and c['rate'] == bench.FS][:2])[:s]
    mix = [c for c in cases if c['cond'] == 'mix-ser10'][0]
    mic, far = bench.load(mix['near']), bench.load(mix['far']); a = len(mic) // 2 - s // 2
    for r in (8000, 16000):
        for n, x in (('n', ns), ('m', mic[a:a + s]), ('f', far[a:a + s])):
            t = d / f'{n}{r // 1000}.{os.getpid()}'  # several boards may be timed at once
            bench.save(t, x, r); t.replace(d / f'{n}{r // 1000}.wav')
    return sorted(d.glob('*.wav'))

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--chip', required=True); p.add_argument('--on', required=True); p.add_argument('--build', default=str(ROOT / 'build-a7'))
    p.add_argument('--registry', action='append', default=[]); p.add_argument('--engines'); p.add_argument('--dir', default='/tmp/ovq')
    a = p.parse_args()
    eng = {}
    for f in [ROOT / 'bench/engines.json', *a.registry]: eng |= json.load(open(f))
    if a.engines: eng = {k: eng[k] for k in a.engines.split(',')}
    files, todo = {f.name: f for f in clips()}, []
    for name, e in eng.items():
        if 'board' in e:
            files |= {pathlib.Path(f).name: pathlib.Path(f.format(root=ROOT)) for f in e['board']['files']}; cmd = e['board']['cmd']
        elif len(e['cmd']) == 1 and e['cmd'][0].startswith('{build}/'):
            b = pathlib.Path(a.build) / e['cmd'][0][8:]; files[b.name] = b; cmd = './' + b.name
        else: print(f'{name}: no build for a camera, skipped', file=sys.stderr); continue
        for t in ('ns', 'aec', 'agc'):
            if t in e: todo += [(name, t, r, cmd, e[t]) for r in (8, 16)]
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w') as t:
        for n, f in files.items(): t.add(f, n)
    on, d = shlex.split(a.on), shlex.quote(a.dir)
    # one engine's file at a time would need less room; these fit a 13 MB /tmp
    subprocess.run(on + [f'mkdir {d} && tar -xf - -C {d}'], input=buf.getvalue(), check=True)
    try:
        sh = ['echo 1000 > /proc/self/oom_score_adj', f'cd {d}', 'cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 2>/dev/null || echo 0']
        for i, (name, t, r, cmd, kv) in enumerate(todo):
            io_ = f'--near n{r}.wav' if t != 'aec' else f'--near m{r}.wav --far f{r}.wav'
            sh.append(f'for p in 1 2 3; do rm -f s; {cmd} {io_} --out o.wav --stats s ' + ' '.join('--set ' + shlex.quote(k) for k in kv) + f' >/dev/null 2>&1; echo "{i} $p $(cat s 2>/dev/null)"; done')
        out = subprocess.run(on + ['\n'.join(sh)], capture_output=True, text=True).stdout.splitlines()
    finally: subprocess.run(on + [f'rm -r {d}'])
    mhz, new = int(out[0]) // 1000, []
    for l in out[1:]:
        i, k, js = (l + ' ').split(' ', 2); js = js.strip(); name, t, r = todo[int(i)][:3]
        if not js: print(f'{name} {t} {r} kHz: failed or not supported', file=sys.stderr); continue
        s = json.loads(js); new.append(dict(chip=a.chip, engine=name, task=t, rate=r * 1000, cpu_pct=round(s['cpu_pct'], 2), worst_frame_ms=round(s['worst_frame_ms'], 2), max_rss_kb=s['max_rss_kb'], mhz=mhz or '') | {'pass': k})
        print(a.chip, name, t, r, k, s['cpu_pct'])
    import fcntl
    lock = open(ROOT / 'work/cpu/lock', 'w'); fcntl.flock(lock, fcntl.LOCK_EX)
    f = ROOT / 'results/cpu.csv'; done = {(r['chip'], r['engine']) for r in new}
    old = [r for r in csv.DictReader(f.open()) if (r['chip'], r['engine']) not in done] if f.exists() else []
    with f.open('w', newline='') as h:
        w = csv.DictWriter(h, FIELDS, lineterminator='\n'); w.writeheader(); w.writerows(old + new)

if __name__ == '__main__': main()
