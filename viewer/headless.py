#!/usr/bin/env python3
"""Draw the Foresight viewer in a headless browser, for the viewer test and for screenshots
(viewer/DESIGN.md 6.2, 7). Standard library only.

    viewer/headless.py dump <stream> <scene> <at> [<speed>]        prints what the page drew, as JSON
    viewer/headless.py shot <stream> <scene> <at> <png> [<speed>]  a 1920x1080 picture of the page
    viewer/headless.py live <stream> <scene>                       the page playing in real time, with keys

For dump, <stream> may instead be a static replay page (a .html file made by tools/static_replay.py): the
page is then opened from the file, with no server.

<scene> is the scene's number (1 to 5). <at> is "end" (the scene's end frame), "panel" (its honesty
panel), or a frame number n; for dump also a comma-separated list of those, drawn one after the other
in one page, which prints a JSON list (the viewer test uses it: one browser start per list), or
play:<ms>[,<ms>...], what the page shows after playing from the scene's start for that much wall time
(the page's play= hook, DESIGN 2.10's pacing); or "all", every frame of the scene read back from the DOM.
<speed> is the denominator of the speed chosen (1, 4, 10 or 20), as the URL parameter speed=.

live loads the page as a viewer does (/?scene=<scene>: no at, no dump, no play), so that it plays on its own
requestAnimationFrame loop in real time, and drives it through the DevTools protocol (the browser started
with --remote-debugging-port=0, its port read from the profile's DevToolsActivePort): it presses keys
(Input.dispatchKeyEvent) and reads what the page shows (Runtime.evaluate: its playback state, the
performance.now() of the reading, the texts in the DOM by key, the resources it loaded). It prints the
readings as JSON for the viewer test (V12), which judges them; the wall-clock waits here only space the
readings, and nothing of them is put on screen.

Starts viewer/serve.py replay <stream> on a free port of 127.0.0.1 for the time it takes. The browser
is the first of chromium, chromium-browser, google-chrome on the PATH, else Chrome or Edge on the
Windows side of WSL (reaching the server on localhost; .wslconfig has networkingMode=mirrored). With
none, it says so and ends with status 2.

The browser's profile (and the screenshot, before it is copied out) is build/viewer-profile/ in the
worktree, passed to a Windows browser as its \\\\wsl.localhost path (DESIGN.md 7: nothing outside the
worktree's build/ is written or deleted). One run at a time: a lock on build/viewer-profile.lock.
Status 1 when the page wrote no dump: that is a failure to record, never retried here.
"""
import base64
import fcntl
import html
import json
import os
import shutil
import socket
import subprocess
import sys
import time
import urllib.parse
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROFILE = os.path.join(ROOT, "build", "viewer-profile")
WINDOWS = ["/mnt/c/Program Files/Google/Chrome/Application/chrome.exe",
           "/mnt/c/Program Files (x86)/Google/Chrome/Application/chrome.exe",
           "/mnt/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe",
           "/mnt/c/Program Files/Microsoft/Edge/Application/msedge.exe"]
TIMEOUT = 180


def browser():
    for name in ("chromium", "chromium-browser", "google-chrome"):
        p = shutil.which(name)
        if p:
            return p, False
    for p in WINDOWS:
        if os.path.exists(p):
            return p, True
    return None, False


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def winpath(path):
    return subprocess.run(["wslpath", "-w", path], capture_output=True, text=True, check=True).stdout.strip()


def file_url(path, windows):
    """A file: URL of path for the browser (a Windows browser reaches it as \\\\wsl.localhost\\...)."""
    if windows:
        return "file:" + urllib.parse.quote(winpath(path).replace("\\", "/"), safe="/:")
    return "file://" + urllib.parse.quote(os.path.abspath(path))


def usage():
    print(__doc__, file=sys.stderr)
    return 2


class WS:
    """A minimal WebSocket client (RFC 6455) for the DevTools protocol: text frames, client masking, no
    extensions."""

    def __init__(self, host, port, path):
        self.s = socket.create_connection((host, port), timeout=30)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(("GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (path, host, port, key)).encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            chunk = self.s.recv(4096)
            if not chunk:
                raise EOFError("no handshake")
            buf += chunk
        head, self.buf = buf.split(b"\r\n\r\n", 1)
        if b" 101 " not in head.split(b"\r\n")[0]:
            raise IOError("handshake refused: %r" % head[:200])
        self.id = 0

    def send(self, text):
        data = text.encode()
        hdr = bytearray([0x81])
        n = len(data)
        if n < 126:
            hdr.append(0x80 | n)
        elif n < 65536:
            hdr.append(0x80 | 126)
            hdr += n.to_bytes(2, "big")
        else:
            hdr.append(0x80 | 127)
            hdr += n.to_bytes(8, "big")
        mask = os.urandom(4)
        hdr += mask
        self.s.sendall(bytes(hdr) + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def _need(self, k):
        while len(self.buf) < k:
            chunk = self.s.recv(65536)
            if not chunk:
                raise EOFError("socket closed")
            self.buf += chunk

    def recv(self):
        msg = b""
        while True:
            self._need(2)
            b0, b1 = self.buf[0], self.buf[1]
            n, off = b1 & 0x7F, 2
            if n == 126:
                self._need(4)
                n, off = int.from_bytes(self.buf[2:4], "big"), 4
            elif n == 127:
                self._need(10)
                n, off = int.from_bytes(self.buf[2:10], "big"), 10
            self._need(off + n)
            payload, self.buf = self.buf[off:off + n], self.buf[off + n:]
            op = b0 & 0x0F
            if op == 8:
                raise EOFError("closed by the browser")
            if op in (0, 1, 2):
                msg += payload
                if b0 & 0x80:
                    return msg.decode("utf-8", "replace")

    def call(self, method, params=None):
        self.id += 1
        self.send(json.dumps({"id": self.id, "method": method, "params": params or {}}))
        while True:
            r = json.loads(self.recv())
            if r.get("id") == self.id:
                if "error" in r:
                    raise IOError("%s: %s" % (method, r["error"]))
                return r.get("result", {})


# What the page shows, read in one evaluation: its playback state (the page's own variables), the time of the
# reading on the page's clock, the texts in the DOM by key (lines of a wrapped text joined by a space), and
# the resources it has loaded. The DOM is read here, not through the page's own helpers.
LIVE_STATE = """JSON.stringify((() => {
  const sc = scenes[si], fr = sc ? sc.frames[fi] : null, texts = {};
  for (const t of document.querySelectorAll('#sheet text[data-key]')) {
    const ts = t.querySelectorAll('tspan');
    texts[t.getAttribute('data-key')] = ts.length ? [...ts].map(s => s.textContent).join(' ') : t.textContent;
  }
  return {now: performance.now(), scene: sc ? sc.rec.scene : null, si: si, fi: fi, n: fr ? fr.n : null,
          tick: fr ? fr.tick : null, sim: simTick, phase: phase, panelKey: panelKey, playing: playing,
          chosen: chosen, texts: texts, res: performance.getEntriesByType('resource').map(e => e.name),
          origin: location.origin};
})())"""

KEYS = {"s": ("s", "KeyS", 83, "s"), "h": ("h", "KeyH", 72, "h"), "space": (" ", "Space", 32, " "),
        "right": ("ArrowRight", "ArrowRight", 39, None), "left": ("ArrowLeft", "ArrowLeft", 37, None),
        "pagedown": ("PageDown", "PageDown", 34, None), "pageup": ("PageUp", "PageUp", 33, None),
        "home": ("Home", "Home", 36, None)}

# The session (V12): (wait in seconds, then a key to press or a reading to take, its label). The readings are
# placed where the first scene of a stream from fs_scene has no slow frame (scene 1: the first slow tick is
# 1317) except G and H, which are meant to fall in it; the test checks where each fell. Each key's entry
# carries t, the page's performance.now() read right after the key was let go. Each Home is pressed while the
# page is far from the first frame (0.6 s played at speed 1 before the first and the fourth, about 950 ticks
# before the second and 300 before the third) and judged on the reading after it (A, C, E and G0), so that a
# Home that does nothing leaves that reading hundreds of ticks from where V12 models it.
LIVE_SCRIPT = [
    (0.6, "home", None), (0.15, "read", "A speed 1"), (0.8, "read", "B speed 1"),
    (0.0, "s", None), (0.0, "home", None), (0.2, "read", "C speed 1/4"), (1.0, "read", "D speed 1/4"),
    (0.0, "s", None), (0.0, "home", None), (0.2, "read", "E speed 1/20"), (1.0, "read", "F speed 1/20"),
    (0.0, "s", None), (0.6, "home", None), (0.2, "read", "G0 after Home"), (1.4, "read", "G slow window"),
    (1.0, "read", "H slow window"),
    (0.0, "space", None), (0.2, "read", "I paused"), (0.6, "read", "J still paused"),
    (0.0, "right", None), (0.2, "read", "K right"), (0.0, "left", None), (0.2, "read", "L left"),
    (0.0, "h", None), (0.2, "read", "M panel"), (0.0, "h", None), (0.2, "read", "N back from the panel"),
    (0.0, "pagedown", None), (0.2, "read", "O next scene"), (0.0, "pageup", None), (0.2, "read", "P scene before"),
    (0.0, "space", None), (0.5, "read", "Q playing again"),
]


def live(exe, windows, port, scene):
    """The page in real time (see the module's doc). Returns the readings, or raises OSError/EOFError."""
    portfile = os.path.join(PROFILE, "DevToolsActivePort")
    if os.path.exists(portfile):
        os.remove(portfile)
    url = "http://localhost:%d/?%s" % (port, urllib.parse.urlencode({"scene": scene}))
    args = [exe, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--window-size=1920,1080",
            "--force-device-scale-factor=1", "--no-first-run", "--no-default-browser-check", "--disable-extensions",
            "--remote-debugging-port=0", "--user-data-dir=" + (winpath(PROFILE) if windows else PROFILE), url]
    chrome = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    bws = None
    try:
        for _ in range(300):
            if os.path.exists(portfile) and len(open(portfile).read().split()) >= 2:
                break
            time.sleep(0.1)
        dport, bpath = open(portfile).read().split()[:2]
        dport = int(dport)
        bws = WS("127.0.0.1", dport, bpath)
        page = None
        for _ in range(100):
            for t in json.loads(urllib.request.urlopen("http://127.0.0.1:%d/json/list" % dport, timeout=5).read()):
                if t.get("type") == "page" and ":%d/" % port in t.get("url", ""):
                    page = t
            if page:
                break
            time.sleep(0.1)
        if page is None:
            raise IOError("the page did not open")
        ws = WS("127.0.0.1", dport, urllib.parse.urlsplit(page["webSocketDebuggerUrl"]).path)

        def read():
            r = ws.call("Runtime.evaluate", {"expression": LIVE_STATE, "returnByValue": True})
            v = r.get("result", {}).get("value")
            return json.loads(v) if v else {"error": r}

        st = {}
        for _ in range(300):
            try:
                st = read()
            except IOError:
                st = {}
            if st.get("scene") is not None and st.get("texts"):
                break
            time.sleep(0.05)
        out = [dict(st, label="loaded")]
        for wait, act, label in LIVE_SCRIPT:
            if wait:
                time.sleep(wait)
            if act == "read":
                out.append(dict(read(), label=label))
            else:
                k, code, vk, text = KEYS[act]
                for typ in ("keyDown", "keyUp"):
                    p = {"type": typ, "key": k, "code": code, "windowsVirtualKeyCode": vk, "nativeVirtualKeyCode": vk}
                    if text and typ == "keyDown":
                        p["text"] = text
                    ws.call("Input.dispatchKeyEvent", p)
                # the page's clock right after the key (V12 models the clock from a Home press from this time)
                r = ws.call("Runtime.evaluate", {"expression": "performance.now()", "returnByValue": True})
                out.append({"label": "key " + act, "t": r.get("result", {}).get("value")})
        return out
    finally:
        if bws is not None:
            try:
                bws.call("Browser.close")
            except (OSError, EOFError, ValueError):
                pass
        try:
            chrome.wait(timeout=20)
        except subprocess.TimeoutExpired:
            chrome.kill()


def main():
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "live":
        a = a + ["live"]
    if len(a) < 4 or a[0] not in ("dump", "shot", "live"):
        return usage()
    what, stream, scene, at = a[0], a[1], a[2], a[3]
    if what == "live":
        if len(a) != 4:
            return usage()
        speed = png = None
    elif what == "dump":
        if len(a) > 5:
            return usage()
        speed = a[4] if len(a) == 5 else None
        png = None
    else:
        if len(a) not in (5, 6) or "," in at:
            return usage()
        png = os.path.abspath(a[4])
        speed = a[5] if len(a) == 6 else None
    if not os.path.isfile(stream):
        print("headless: no such stream: %s" % stream, file=sys.stderr)
        return 2
    static = stream.endswith(".html")
    if static and what != "dump":
        return usage()
    exe, windows = browser()
    if exe is None:
        print("headless: no browser found (chromium, google-chrome, or Chrome or Edge on Windows)", file=sys.stderr)
        return 2
    os.makedirs(PROFILE, exist_ok=True)
    lock = open(PROFILE + ".lock", "w")
    fcntl.flock(lock, fcntl.LOCK_EX)
    port = free_port()
    # a static replay page needs no server: true stands in for it, so that the rest is the same
    srv = subprocess.Popen(["true"] if static else
                           [sys.executable, "-B", os.path.join(ROOT, "viewer", "serve.py"), "replay",
                            os.path.abspath(stream), "--port", str(port)],
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        for _ in range(0 if static else 100):
            if srv.poll() is not None:
                print("headless: viewer/serve.py ended: %s" % srv.stderr.read().decode("utf-8", "replace").strip(),
                      file=sys.stderr)
                return 1
            try:
                urllib.request.urlopen("http://127.0.0.1:%d/info" % port, timeout=1).read()
                break
            except OSError:
                time.sleep(0.1)
        if what == "live":
            try:
                sys.stdout.write(json.dumps(live(exe, windows, port, scene)) + "\n")
            except (OSError, EOFError, ValueError) as e:
                print("headless: the live session failed: %s" % e, file=sys.stderr)
                return 1
            return 0
        if at.startswith("play:"):
            if what != "dump":
                return usage()
            q = {"scene": scene, "play": at[len("play:"):]}
        else:
            q = {"scene": scene, "at": at}
        if speed is not None:
            q["speed"] = speed
        if what == "dump":
            q["dump"] = "1"
        url = "http://localhost:%d/?%s" % (port, urllib.parse.urlencode(q, safe=","))
        if static:
            url = file_url(stream, windows) + "?" + urllib.parse.urlencode(q, safe=",")
        args = [exe, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--window-size=1920,1080",
                "--force-device-scale-factor=1", "--virtual-time-budget=8000", "--no-first-run",
                "--no-default-browser-check", "--disable-extensions",
                "--user-data-dir=" + (winpath(PROFILE) if windows else PROFILE)]
        if what == "dump":
            try:
                r = subprocess.run(args + ["--dump-dom", url], stdin=subprocess.DEVNULL, capture_output=True,
                                   timeout=TIMEOUT)
            except subprocess.TimeoutExpired:
                print("headless: the browser did not finish in %d s" % TIMEOUT, file=sys.stderr)
                return 1
            out = r.stdout.decode("utf-8", "replace")
            i = out.find('<pre id="dump">')
            j = out.find("</pre>", i)
            if i < 0 or j < 0 or j == i + len('<pre id="dump">'):
                print("headless: the page wrote no dump (browser status %d)" % r.returncode, file=sys.stderr)
                return 1
            sys.stdout.write(html.unescape(out[i + len('<pre id="dump">'):j]) + "\n")
        else:
            tmp = os.path.join(PROFILE, "shot.png")
            if os.path.exists(tmp):
                os.remove(tmp)
            try:
                subprocess.run(args + ["--screenshot=" + (winpath(tmp) if windows else tmp), url],
                               stdin=subprocess.DEVNULL, capture_output=True, timeout=TIMEOUT)
            except subprocess.TimeoutExpired:
                print("headless: the browser did not finish in %d s" % TIMEOUT, file=sys.stderr)
                return 1
            if not os.path.isfile(tmp):
                print("headless: the browser wrote no screenshot", file=sys.stderr)
                return 1
            os.makedirs(os.path.dirname(png), exist_ok=True)
            shutil.copyfile(tmp, png)
            print(png)
        return 0
    finally:
        srv.terminate()
        try:
            srv.wait(timeout=5)
        except subprocess.TimeoutExpired:
            srv.kill()
        lock.close()


if __name__ == "__main__":
    sys.exit(main())
