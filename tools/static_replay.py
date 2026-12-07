#!/usr/bin/env python3
"""A static replay page (the independent review's section 8, change 2; PLAN.md decision 64): viewer/index.html with a
recorded stream inside it, so that the replay opens from the file itself in a browser, with no server and nothing
else to install. Standard library only.

    python3 -B -I tools/static_replay.py STREAM OUT.html

STREAM is a scene stream (.jsonl or .jsonl.gz, as viewer/serve.py takes it). The page is viewer/index.html
unchanged but for one element put before its script: <script type="text/plain" id="stream-embedded"
data-file="<the stream's file name>">, which holds the stream's lines exactly; the page reads them from there
instead of from /info and /stream (index.html, start()). Every line must be a JSON object, and no line may hold
"</" or "<!--" (the element could not hold them as they are). OUT must not exist. Prints one line; exit 0, or 1 with the reason.
The viewer test checks that the page so made draws every frame of every scene as the served page does (V15).
"""
import gzip
import html
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MARK = "\n<script>\n"


def fail(msg):
    print("static_replay: " + msg, file=sys.stderr)
    return 1


def main(argv):
    if len(argv) != 3:
        return fail("usage: static_replay.py STREAM OUT.html")
    src, out = argv[1], argv[2]
    if os.path.exists(out):
        return fail("%s exists" % out)
    try:
        if src.endswith(".gz"):
            with gzip.open(src, "rb") as f:
                raw = f.read()
        else:
            with open(src, "rb") as f:
                raw = f.read()
        text = raw.decode("utf-8")
    except (OSError, UnicodeDecodeError) as e:
        return fail("cannot read %s: %s" % (src, e))
    if not text.endswith("\n"):
        return fail("%s does not end with a newline" % src)
    lines = text[:-1].split("\n")
    for n, line in enumerate(lines, 1):
        try:
            if not isinstance(json.loads(line), dict):
                return fail("%s line %d is not a JSON object" % (src, n))
        except ValueError:
            return fail("%s line %d is not JSON" % (src, n))
    for bad in ("</", "<!--"):
        if bad in text:
            return fail("%s holds \"%s\", which the page's element cannot hold as it is" % (src, bad))
    with open(os.path.join(ROOT, "viewer", "index.html"), encoding="utf-8") as f:
        page = f.read()
    if page.count(MARK) != 1:
        return fail("viewer/index.html: its script tag is not where this tool expects it")
    name = os.path.basename(src)
    element = '\n<script type="text/plain" id="stream-embedded" data-file="%s">%s</script>' % (
        html.escape(name, quote=True), text)
    with open(out, "w", encoding="utf-8") as f:
        f.write(page.replace(MARK, element + MARK, 1))
    print("static_replay: %s, %d lines of %s in it (open it in a browser)" % (out, len(lines), name))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
