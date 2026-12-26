"""Launch the staged Waypoint.app with a local WebEngine fixture in a private window."""
import argparse
import os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import subprocess
import tempfile
import threading

rendered = threading.Event()


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/ready":
            rendered.set()
            self.send_response(204)
            self.end_headers()
        elif self.path == "/":
            page = b"""<!doctype html><title>Waypoint preview</title>
            <style>body{background:#15161a;color:#fff;font:20px system-ui;padding:8vw}</style>
            <h1>Local page loaded</h1><p>Testing the packaged browser on macOS.</p>
            <script>requestAnimationFrame(() => fetch('/ready'))</script>"""
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(page)
        else:
            self.send_error(404)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    args = parser.parse_args()
    app = args.bundle.resolve()
    executable = app / "Contents/MacOS/Waypoint"
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)
    with tempfile.TemporaryDirectory() as folder, ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
        image = Path(folder) / "window.png"
        env = {key: os.environ[key] for key in ("HOME", "USER", "TMPDIR", "LANG") if key in os.environ}
        env.update(PATH="/usr/bin:/bin", OMARCHY_LOOK_SCREENSHOT=str(image), OMARCHY_LOOK_DELAY_MS="4000")
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            url = f"http://127.0.0.1:{server.server_port}/"
            subprocess.run([executable, "--private", url], env=env, cwd=folder, check=True, timeout=30)
        finally:
            server.shutdown()
        if not rendered.is_set() or not image.exists() or image.stat().st_size == 0:
            raise SystemExit("The renderer did not confirm the page and window capture.")
        print("Verified bundle signature, local page rendering, window capture and clean exit.")


if __name__ == "__main__":
    main()
