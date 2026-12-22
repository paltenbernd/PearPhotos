#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Smoke test of the web version: serves build/wasm with the headers for cross-origin isolation
(as nginx does), starts it in a headless Chromium/Chrome and checks that
- the program has started (it sets the title of the tab to "Pear Photos"),
- the window has been drawn (the screenshot is not empty),
- the browser console contains no errors,
- the idle program does not keep the processor busy (threads that do not sleep).

    pip install playwright pillow psutil && playwright install chromium    (or use an installed Chrome)
    python3 packaging/smoke-test-wasm.py build/wasm build/wasm-screenshot.png
"""
import functools
import http.server
import io
import shutil
import sys
import threading
import time

import psutil
from PIL import Image, ImageStat
from playwright.sync_api import sync_playwright

WEB_DIR, SCREENSHOT = sys.argv[1], sys.argv[2]
TIMEOUT_S = 120
MAX_IDLE_CPU = 50  # percent of one core, all processes of the browser together


class Handler(http.server.SimpleHTTPRequestHandler):
    """Static files with the headers nginx sends (threads need cross-origin isolation)."""

    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm", ".js": "text/javascript"}

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def log_message(self, *args):
        pass


def browser_path():
    """An installed Chrome/Chromium, or None for the one of Playwright."""
    for name in ("google-chrome", "chromium", "chromium-browser"):
        found = shutil.which(name)
        if found:
            return found
    return None


def idle_cpu(seconds: float = 10) -> float:
    """CPU use of all browser processes (children of this script) in percent of one core."""
    processes = psutil.Process().children(recursive=True)
    for process in processes:
        try:
            process.cpu_percent(None)
        except psutil.Error:
            pass
    time.sleep(seconds)
    total = 0.0
    for process in processes:
        try:
            total += process.cpu_percent(None)
        except psutil.Error:
            pass
    return total


def drawn(png: bytes) -> bool:
    """Whether the picture shows more than one plain colour."""
    image = Image.open(io.BytesIO(png)).convert("L")
    return ImageStat.Stat(image).stddev[0] > 8


def main() -> int:
    server = http.server.ThreadingHTTPServer(
        ("127.0.0.1", 0), functools.partial(Handler, directory=WEB_DIR))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_port}/index.html"

    errors = []
    with sync_playwright() as p:
        executable = browser_path()
        browser = p.chromium.launch(executable_path=executable) if executable else p.chromium.launch()
        page = browser.new_page(viewport={"width": 1400, "height": 900})
        page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
        page.on("pageerror", lambda e: errors.append(str(e)))
        start = time.time()
        page.goto(url)
        title, png = "", b""
        while time.time() - start < TIMEOUT_S:
            time.sleep(2)
            title = page.title()
            png = page.screenshot()
            if title == "Pear Photos" and drawn(png):
                break
        time.sleep(3)
        cpu = idle_cpu()
        png = page.screenshot()
        isolated = page.evaluate("crossOriginIsolated")
        open(SCREENSHOT, "wb").write(png)
        browser.close()
    server.shutdown()

    print(f"Start: {time.time() - start:.1f} s, title: {title!r}, cross-origin isolated: {isolated}, "
          f"idle CPU: {cpu:.0f} % (at most {MAX_IDLE_CPU} %)")
    for e in errors:
        print(f"Console error: {e}")
    ok = title == "Pear Photos" and drawn(png) and isolated and not errors and cpu <= MAX_IDLE_CPU
    print("OK" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
