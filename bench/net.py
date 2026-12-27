# SPDX-License-Identifier: BSD-3-Clause
"""Download with patience: a busy server is not a failed reproduction."""
import http.client, sys, time, urllib.error, urllib.request

def get(url, tries=6, wait=2.0):
    """The body. Tries again, waiting 2, 4, 8, 16, 32 s, after anything that may
    pass: no connection, a cut transfer, 429 or a 5xx. A 404 fails at once."""
    for left in range(tries - 1, -1, -1):
        try:
            with urllib.request.urlopen(url, timeout=60) as r: return r.read()
        except (OSError, http.client.HTTPException) as e:
            code = getattr(e, 'code', None)
            if not left or (code and code != 429 and code < 500): raise
            print(f'{url}: {e}; again in {wait:.0f} s', file=sys.stderr)
        time.sleep(wait); wait *= 2
