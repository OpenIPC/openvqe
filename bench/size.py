#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""size.py [build] [name=lib.so,lib.so ...]: what an engine adds to a firmware
image. Writes results/size.csv.

A program here counts as its size over `passthrough`, which has the same main
and C library: stripped code and constants, and the growth of a squashfs (xz,
128 KB blocks) holding it beside passthrough. Named shared libraries count
whole. Needs mksquashfs and a static build (-DOVQ_STATIC=ON)."""
import csv, pathlib, shutil, subprocess, sys, tempfile
ROOT = pathlib.Path(__file__).resolve().parent.parent
a = sys.argv[1:]; build = pathlib.Path(a.pop(0)) if a and '=' not in a[0] else ROOT / 'build-a7'
def loaded(p):
    # bytes of the file that the program headers load: code, constants, data
    out = subprocess.run(['readelf', '-lW', str(p)], capture_output=True, text=True, check=True).stdout
    return sum(int(l.split()[4], 16) for l in out.splitlines() if l.split()[:1] == ['LOAD'])
def squash(files):
    with tempfile.TemporaryDirectory() as t:
        d = pathlib.Path(t) / 'd'; d.mkdir()
        for f in files: shutil.copy(f, d)
        o = pathlib.Path(t) / 'o'
        subprocess.run(['mksquashfs', d, o, '-comp', 'xz', '-b', '128K', '-noappend', '-no-progress', '-quiet', '-all-root', '-all-time', '0', '-mkfs-time', '0', '-nopad'], check=True, stdout=subprocess.DEVNULL)
        return o.stat().st_size
base = build / 'passthrough'; rows = {}
for e in ('openvqe', 'openvqe-fixed', 'speexdsp-fixed', 'speexdsp-float', 'webrtc', 'rnnoise01', 'gtcrn'):
    p = build / e; rows[e] = (loaded(p) - loaded(base), squash([base, p]) - squash([base]))
for x in a:
    n, l = x.split('=', 1); l = l.split(','); rows[n] = (sum(map(loaded, l)), squash([base, *l]) - squash([base]))
F = ROOT / 'results/size.csv'
old = {r['engine']: (r['code_bytes'], r['squashfs_bytes']) for r in csv.DictReader(F.open())} if F.exists() else {}
with F.open('w', newline='') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(('engine', 'code_bytes', 'squashfs_bytes')); w.writerows((k, *v) for k, v in (old | rows).items())
print(F.read_text())
