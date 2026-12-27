#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Fetch the pinned clips of dataset.tsv into data/, checking each SHA-256.

Nothing is re-hosted here: the clips come from Microsoft's DNS and AEC
Challenge repositories. docs/dataset.md has their licences."""
import concurrent.futures as cf, hashlib, pathlib, sys, urllib.parse, urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent

def fetch(row):
    sha, dest, repo, commit, path = row
    out = ROOT / 'data' / dest
    if out.exists() and hashlib.sha256(out.read_bytes()).hexdigest() == sha:
        return 0
    url = f'https://media.githubusercontent.com/media/{repo}/{commit}/{urllib.parse.quote(path)}'
    for attempt in range(3):
        try:
            blob = urllib.request.urlopen(url, timeout=60).read()
            break
        except OSError:
            if attempt == 2:
                raise
    if hashlib.sha256(blob).hexdigest() != sha:
        sys.exit(f'{dest}: wrong SHA-256')
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(blob)
    return 1

rows = [l.rstrip('\n').split('\t') for l in open(ROOT / 'bench/dataset.tsv') if not l.startswith('#')]
with cf.ThreadPoolExecutor(8) as ex:
    print(f'{sum(ex.map(fetch, rows))} fetched, {len(rows)} in place')
