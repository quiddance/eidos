#!/usr/bin/env python3
"""A loopback response that stays loading long enough to exercise Stop."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import time


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header('Content-Type', 'text/html; charset=utf-8')
        self.send_header('Content-Length', '4096')
        self.end_headers()
        try:
            prefix = b'<title>Eidos slow page</title><p>Loading fixture</p>'
            self.wfile.write(prefix)
            self.wfile.flush()
            time.sleep(10)
            self.wfile.write(b' ' * (4096 - len(prefix)))
        except (BrokenPipeError, ConnectionResetError):
            pass


server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
print(f'http://127.0.0.1:{server.server_port}/slow', flush=True)
server.serve_forever()
