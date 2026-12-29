# brumm.club's stand-in for the runs in the simulator: no check may reach the real one. On the Mac that runs the
# simulators, brumm.club is this program (/etc/hosts, and a certificate of our own the simulators are told to trust).
#
#   python3 -I ios-try/club.py <port> <certificate and key .pem> <folder>
#
# Writes every request to <folder>/club.txt, one line each: method, path, answer, headers, body. What a device's token
# gets for an answer stands in <folder>/club-answer (204 if there is none); any page is an empty one.
import http.server
import json
import os
import socket
import ssl
import sys

PORT, CERT, OUT = int(sys.argv[1]), sys.argv[2], sys.argv[3]


class Club(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def take(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode(errors="replace")
        code, page = 200, b"<!doctype html><title>brumm.club's stand-in</title><h1>brumm.club's stand-in</h1>"
        if self.path == "/plugin/push":
            try:
                with open(f"{OUT}/club-answer") as f:
                    code, page = int(f.read()), b""
            except (OSError, ValueError):
                code, page = 204, b""
        elif self.path.startswith("/plugin/"):
            code, page = 404, b""
        with open(f"{OUT}/club.txt", "a") as f:
            f.write(json.dumps([self.command, self.path, code, dict(self.headers), body]) + "\n")
        self.send_response(code)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        if code != 204:
            self.send_header("Content-Length", str(len(page)))
        self.end_headers()
        self.wfile.write(page)

    do_GET = do_POST = do_DELETE = do_HEAD = do_OPTIONS = take


class Both(http.server.ThreadingHTTPServer):  # the computer's own address, old and new kind
    address_family = socket.AF_INET6 if socket.has_dualstack_ipv6() else socket.AF_INET

    def server_bind(self):
        if self.address_family == socket.AF_INET6:
            self.socket.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        super().server_bind()


os.makedirs(OUT, exist_ok=True)
server = Both(("", PORT), Club)
context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(CERT)
server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
server.serve_forever()
