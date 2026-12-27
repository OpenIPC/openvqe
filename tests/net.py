# SPDX-License-Identifier: BSD-3-Clause
"""bench/net.py against a server that misbehaves first."""
import http.server, pathlib, sys, threading, urllib.error
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'bench'))
import net
seen = {}
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        n = seen[self.path] = seen.get(self.path, 0) + 1
        bad = {'/busy': 503, '/limit': 429, '/down': 503}.get(self.path) if n < 3 or self.path == '/down' else None
        if self.path == '/gone': bad = 404
        self.send_response(bad or 200)
        self.send_header('Content-Length', '5' if not (self.path == '/cut' and n < 3) else '9')
        self.end_headers(); self.wfile.write(b'hello')
s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H)
threading.Thread(target=s.serve_forever, daemon=True).start()
u = f'http://127.0.0.1:{s.server_port}'
for p in ('/busy', '/limit', '/cut'): assert net.get(u + p, wait=.01) == b'hello' and seen[p] == 3, p
for p, n in (('/gone', 1), ('/down', 4)):
    try: net.get(u + p, tries=4, wait=.01); raise SystemExit(f'{p} did not fail')
    except urllib.error.HTTPError: assert seen[p] == n, (p, seen[p])
