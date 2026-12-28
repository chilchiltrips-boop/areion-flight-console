#!/usr/bin/env python3
"""Local-only Areion D4 console. No internet, no proxy, no dependencies."""
import http.server
from pathlib import Path
import webbrowser
from functools import partial
ROOT = Path(__file__).resolve().parents[1] / "web"
URL = "http://127.0.0.1:5173/d4.html"
class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()
if __name__ == "__main__":
    with http.server.ThreadingHTTPServer(("127.0.0.1", 5173), partial(Handler, directory=str(ROOT))) as server:
        print("Connect to aerion_drone Wi-Fi, then open", URL)
        webbrowser.open(URL)
        try: server.serve_forever()
        except KeyboardInterrupt: pass
