#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""compare.py REFERENCE results.json...: each engine against one, clip by clip.

Prints the mean difference per condition with its 95% bootstrap interval.
+ is better, - is worse, and = means the interval includes zero."""
import collections, json, sys
import numpy as np
from bench import METRICS, ci

LOWER = {'rumble_db', 'clipped', 'room_db'}  # less is better
SKIP = {'level', 'delay_ms', 'sig', 'bak', 'pesq'}
ref, rows = sys.argv[1], [r for f in sys.argv[2:] for r in json.load(open(f)) if not r.get('unsupported')]
by = collections.defaultdict(dict)
for r in rows: by[(r['task'], r['cond'], r['rate'], r['engine'])][r['clip']] = r
for task in ('ns', 'aec', 'hpf', 'agc'):
    engines = [e for e in dict.fromkeys(r['engine'] for r in rows if r['task'] == task) if e != ref]
    ms = [m for m in METRICS[task] if m not in SKIP]
    if not engines: continue
    print(f'\n#### {task}: difference from {ref}\n\n| condition | score | ' + ' | '.join(engines) + ' |\n' + '|---' * (len(engines) + 2) + '|')
    for cond, rate in dict.fromkeys((r['cond'], r['rate']) for r in rows if r['task'] == task):
        base = by.get((task, cond, rate, ref), {})
        for m in ms:
            cells = []
            for e in engines:
                q = by[(task, cond, rate, e)]
                d = [q[k][m] - base[k][m] for k in q if k in base and m in q[k] and m in base[k]]
                if not d: cells.append(''); continue
                a, lo, hi = ci(d); lo, hi = (-hi, -lo) if m in LOWER else (lo, hi); cells.append(f"{a:+.2f} {'+' if lo > 0 else '-' if hi < 0 else '='}")
            if any(cells) and not all(c.startswith(('+0.00 =', '-0.00 =')) for c in cells): print(f'| {cond} {rate // 1000}k | {m} | ' + ' | '.join(cells) + ' |')
