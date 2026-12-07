#!/usr/bin/env python3
"""The viewer's screenshots of a scene stream (viewer/DESIGN.md 6.2). Standard library only.

    viewer/shots.py <stream.jsonl[.gz]> [<scene> ...]

For every scene of the stream (or the scenes named), through viewer/headless.py shot, into
viewer/screenshots/<stream stem>-scene<n>-<what>.png:

  last        the scene's end frame (at=end)
  panel       its honesty panel (at=panel)
  running     the frame shown 120 ticks after the scene's first hazard.seen (the reference's running
              frame), when the scene has a hazard.seen
  killed      the first frame at or after ai.killed, when the scene has one (scene 4)
  restarting  the first frame at or after ai.restart, when the scene has one (scene 4)

Each is drawn at the default speed, as the page plays it. Prints each file written; ends 1 if any
screenshot failed, 2 when headless.py cannot run (no browser).
"""
import gzip
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def scenes_of(path):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rb") as f:
        text = f.read().decode("utf-8")
    out = []
    for line in text.split("\n"):
        if not line.startswith("{"):
            continue
        r = json.loads(line)
        if r.get("t") == "scene":
            out.append({"rec": r, "frames": [], "events": []})
        elif out and r.get("t") == "frame":
            out[-1]["frames"].append(r)
        elif out and r.get("t") == "event":
            out[-1]["events"].append(r)
    return out


def shown_at(frames, tick):
    """The frame the page shows at a tick: the last whose tick has been reached."""
    best = None
    for fr in frames:
        if fr["tick"] <= tick:
            best = fr
    return best


def first_from(frames, tick):
    for fr in frames:
        if fr["tick"] >= tick:
            return fr
    return None


def main():
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    stream = sys.argv[1]
    want = set(sys.argv[2:])
    stem = os.path.basename(stream)
    for ext in (".gz", ".jsonl"):
        if stem.endswith(ext):
            stem = stem[:-len(ext)]
    rc = 0
    for sc in scenes_of(stream):
        n = str(sc["rec"]["scene"])
        if want and n not in want or not sc["frames"]:
            continue
        shots = [("last", "end"), ("panel", "panel")]
        seen = [e["tick"] for e in sc["events"] if e.get("type") == "hazard.seen"]
        if seen:
            fr = shown_at(sc["frames"], min(seen) + 120)
            if fr:
                shots.append(("running", str(fr["n"])))
        for what, ev in (("killed", "ai.killed"), ("restarting", "ai.restart")):
            ticks = [e["tick"] for e in sc["events"] if e.get("type") == ev]
            fr = first_from(sc["frames"], ticks[0]) if ticks else None
            if fr:
                shots.append((what, str(fr["n"])))
        for what, at in shots:
            png = os.path.join(ROOT, "viewer", "screenshots", "%s-scene%s-%s.png" % (stem, n, what))
            r = subprocess.run([sys.executable, "-B", os.path.join(ROOT, "viewer", "headless.py"), "shot", stream, n,
                                at, png], capture_output=True, text=True)
            if r.returncode == 2:
                print(r.stderr.strip(), file=sys.stderr)
                return 2
            if r.returncode != 0:
                print("shots: scene %s %s (at=%s) failed: %s" % (n, what, at, r.stderr.strip()), file=sys.stderr)
                rc = 1
                continue
            print("%s  (scene %s, at=%s)" % (os.path.relpath(png), n, at))
    return rc


if __name__ == "__main__":
    sys.exit(main())
