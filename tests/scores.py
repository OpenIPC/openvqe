#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""The click score at its edges: an engine that puts out silence, a clip with
no click in a pause, and a results page made from such scores."""
import pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'bench'))
import numpy as np
import bench, report
np.seterr(all='raise', under='ignore')
n = 6 * bench.FS; talk = np.zeros(n); talk[:n // 2] = .05 * np.random.default_rng(0).normal(size=n // 2)
click = np.zeros(n); at = [t for t in range(n // 2 + 4000, n - 4000, 4000)]; click[at] = .3
assert abs(bench.click_db(talk, talk + click, talk + click, at)) < .5
assert abs(bench.click_db(talk, talk + click, .5 * (talk + .1 * click), at) - 20) < .5
assert bench.click_db(talk, talk + click, np.zeros(n), at) is None, 'silence'
assert bench.click_db(talk, talk + click, talk, range(2 * bench.FS + 1, n // 2 - 400, 1000)) is None, 'no click in a pause'
real = report.load()
without = {k: {m: x for m, x in v.items() if not (k[0] == 'openvqe' and m == 'click_db')} for k, v in real.items()}
report.load = lambda: without
row = next(r for r in report.tables()['clicks'] if r.startswith('| **OpenVQE** |'))
assert row.count('–') == 2, row
print('ok')
