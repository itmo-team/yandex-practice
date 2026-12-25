from http.server import BaseHTTPRequestHandler, HTTPServer
from threading import Thread
import socket
import subprocess
import sys


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/prices")
            self.end_headers()
        elif self.path == "/prices":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"<html>price</html>")
        elif self.path == "/empty":
            self.send_response(200)
            self.end_headers()
        elif self.path == "/blank":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b" \r\n\t")
        else:
            self.send_error(404)


with HTTPServer(("127.0.0.1", 0), Handler) as server, socket.socket() as closed:
    closed.bind(("127.0.0.1", 0))
    Thread(target=server.serve_forever, daemon=True).start()
    try:
        subprocess.run([sys.argv[1], f"http://127.0.0.1:{server.server_port}",
                        f"http://127.0.0.1:{closed.getsockname()[1]}"], check=True)
    finally:
        server.shutdown()
