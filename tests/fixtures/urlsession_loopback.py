# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the Mach-O fixtures against an ephemeral loopback-only HTTP server."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import subprocess
import sys
from threading import Thread
from time import sleep


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def response(self, code, length):
        self.send_response(code)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(length))
        self.end_headers()

    def do_GET(self):
        if self.path in ("/redirect", "/loop", "/file-redirect"):
            targets = {"redirect": "/notes", "loop": "/loop", "file-redirect": "file:///nonexistent"}
            body = b"intermediate response\n"
            self.send_response(302)
            self.send_header("Location", targets[self.path[1:]])
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif self.path == "/notes":
            body = b"release notes\n"
            self.response(200, len(body))
            self.wfile.write(body)
        elif self.path == "/truncated":
            self.response(200, 32)
            self.wfile.write(b"short")
        elif self.path == "/empty":
            self.response(200, 0)
        elif self.path == "/cancel":
            chunk = b"notes\n" * 1024
            self.response(200, len(chunk) * 100)
            try:
                for _ in range(100):
                    self.wfile.write(chunk)
                    self.wfile.flush()
                    sleep(0.03)
            except (BrokenPipeError, ConnectionResetError):
                pass
        else:
            body = b"not found\n"
            self.response(404, len(body))
            self.wfile.write(body)


def main(launcher, *guests):
    environment = dict(os.environ, NO_PROXY="127.0.0.1", no_proxy="127.0.0.1")
    environment.pop("DISPLAY", None)
    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        local = f"http://127.0.0.1:{server.server_port}"
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            paths = ("/redirect", "/missing", "/truncated", "/cancel", "/empty", "/loop", "/file-redirect")
            urls = [local + path for path in paths]
            for guest in guests:
                subprocess.run([launcher, guest, *urls], env=environment, timeout=18, check=True)
                leftovers = [path for path in Path(environment["TMPDIR"]).rglob("*") if path.is_file()]
                if leftovers:
                    raise RuntimeError(f"Downloaded files left outside the callbacks: {leftovers}")
                print(f"{os.path.basename(guest)}: redirect, HTTP status, transport failure and cancellation verified")
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    main(*sys.argv[1:])
