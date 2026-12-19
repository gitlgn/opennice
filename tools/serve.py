# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Local web server for the track viewer.

usage: serve.py <export_dir> [port]

Serves viewer/ at / and the exported track files (track_export.py output,
one sub-folder per level) at /data/. Binds to 127.0.0.1 only.
"""
import functools
import http.server
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
VIEWER = os.path.join(HERE, '..', 'viewer')


class Handler(http.server.SimpleHTTPRequestHandler):
    data_dir = None

    def translate_path(self, path):
        p = path.split('?', 1)[0].split('#', 1)[0]
        if p.startswith('/data/'):
            rel = p[len('/data/'):]
            base = self.data_dir
        else:
            rel = p.lstrip('/')
            base = VIEWER
        full = os.path.normpath(os.path.join(base, *[s for s in rel.split('/') if s not in ('', '.', '..')]))
        return full

    def list_directory(self, path):
        if os.path.normpath(path) == os.path.normpath(self.data_dir):
            names = sorted(n for n in os.listdir(path) if os.path.isdir(os.path.join(path, n)))
            body = ('\n'.join(names)).encode()
            self.send_response(200)
            self.send_header('Content-Type', 'text/plain')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return None
        return super().list_directory(path)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    Handler.data_dir = os.path.abspath(sys.argv[1])
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 5190
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', port), Handler)
    print(f'viewer on http://127.0.0.1:{port}/  data={Handler.data_dir}')
    srv.serve_forever()


if __name__ == '__main__':
    sys.exit(main())
