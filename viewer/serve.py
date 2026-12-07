#!/usr/bin/env python3
"""The Foresight viewer's server, on the build host (viewer/DESIGN.md 1.1, 7). Standard library only.

    viewer/serve.py replay [<stream.jsonl[.gz]>] [--port N]

Serves viewer/index.html and a scene stream that was saved, for the page to replay from the start.
With no file named: the newest stream in reports/scenes/ (viewer/newest.py); it says which file it
took. Replay only: live viewing is not built (PLAN.md 12).

Listens on 127.0.0.1 only, port 8643 by default (Trimaran's 8642 stays free). It computes nothing for
the page: it passes the stream's lines on as they are (only the lines that start with "{"), and says
from which file. No request log; every answer is sent with Cache-Control: no-store.

    GET / or /index.html   the page
    GET /info              {"mode": "REPLAY", "file": <the stream's file name>, "done": true}
    GET /stream?from=N     the stream's lines from line N on, one JSON object a line
"""
import argparse
import gzip
import http.server
import json
import os
import sys
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import newest  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = os.path.join(ROOT, "viewer", "index.html")
PORT = 8643


def read_stream(path):
    """The stream's lines that start with "{". The file must be valid UTF-8: an invalid byte is an
    error here, never a silent change."""
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rb") as f:
        text = f.read().decode("utf-8")
    return [l for l in text.split("\n") if l.startswith("{")]


def handler_for(name, lines):
    info = json.dumps({"mode": "REPLAY", "file": name, "done": True}).encode()

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt, *a):
            pass

        def send(self, code, ctype, body):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            url = urllib.parse.urlsplit(self.path)
            if url.path in ("/", "/index.html"):
                with open(PAGE, "rb") as f:
                    self.send(200, "text/html; charset=utf-8", f.read())
            elif url.path == "/info":
                self.send(200, "application/json; charset=utf-8", info)
            elif url.path == "/stream":
                q = urllib.parse.parse_qs(url.query)
                try:
                    n = max(0, int(q.get("from", ["0"])[0]))
                except ValueError:
                    self.send(400, "text/plain; charset=utf-8", b"from=N, a number\n")
                    return
                body = "".join(l + "\n" for l in lines[n:]).encode("utf-8")
                self.send(200, "application/x-ndjson; charset=utf-8", body)
            else:
                self.send(404, "text/plain; charset=utf-8", b"not found\n")

    return Handler


def main():
    ap = argparse.ArgumentParser(description="the Foresight viewer's server (replay only)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    rp = sub.add_parser("replay", help="show a saved scene stream")
    rp.add_argument("file", nargs="?")
    rp.add_argument("--port", type=int, default=PORT)
    args = ap.parse_args()

    if args.file is None:
        args.file = newest.newest()
        if args.file is None:
            print("viewer: no scene stream in reports/scenes/ (host- or qnx-<date>-<commit>.jsonl.gz); "
                  "make scenes records one, or name a file", file=sys.stderr)
            sys.exit(2)
        print("viewer: replaying %s, the newest stream in reports/scenes/" % os.path.relpath(args.file),
              file=sys.stderr)
        print("viewer: to choose another:  make view-replay STREAM=<file>", file=sys.stderr)
    try:
        lines = read_stream(args.file)
    except (OSError, UnicodeDecodeError, EOFError) as e:
        print("viewer: cannot read %s: %s" % (args.file, e), file=sys.stderr)
        sys.exit(2)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), handler_for(os.path.basename(args.file), lines))
    server.daemon_threads = True
    print("viewer: http://127.0.0.1:%d/  (replay of %s, %d lines)" % (args.port, os.path.basename(args.file),
                                                                    len(lines)), file=sys.stderr)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
