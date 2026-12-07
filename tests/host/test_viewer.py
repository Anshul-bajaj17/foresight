#!/usr/bin/env python3
"""make viewer-test: the Foresight viewer against a scene stream (viewer/DESIGN.md 6.2).

    tests/host/test_viewer.py <stream.jsonl[.gz]>

For every scene of the stream, viewer/headless.py draws the page (viewer/index.html, served by
viewer/serve.py) in a headless browser on the scene's special frames, its end frame and its honesty
panel, and reads back what the page drew, by key. The special frames are found from the stream's
events (DESIGN 6.2): the first frame, the scene's first hazard.seen, each vehicle's react, steer.first,
brake.first, hard.start, stop.start and end, ai.killed, ai.restart, ai.first, each of Foresight's mode
changes, slow.start, slow.end, show.end, and the running frame 120 ticks after the first hazard.seen;
each is the frame the page shows at that tick (the last frame whose tick has been reached). They are
drawn at the default speed and again with speed=4, 10 and 20.

The truth is the stream itself and viewer/DESIGN.md: every text the stream gives is drawn, character
for character, and nothing else; each at the place, class, size, weight and colour DESIGN.md gives it
(sections 2 and 5). No expected value is taken from the page, and what the page says it drew (its
"drawn" record) is never compared: every check reads the DOM back (the text each element shows, its
rendered box, opacity and visibility, the shapes' attributes).

  V1  every text against the stream: the drawn keys are exactly the expected ones (the scene labels the
      sheet draws, the frame's texts, the tick labels of its ticks, top.speed except on the end frame;
      on the panel the scene's panel texts and p.file), each text the DOM shows (its lines joined by a
      space) equal to the stream's; the how-common line and the RESULTS-3 rates are named separately
  V2  every drawn text has a key, and no key is drawn twice
  V3  top.speed, as the DOM shows it, is the label of the speed in effect: speed.20 while the frame's slow
      is 1 (when the chosen speed is faster), else the chosen speed's (speed=<d> when the stream labels
      speed.<d>, else 1); absent on the end frame
  V4  the picture follows the frame: every shape in the DOM (data-g, DESIGN 2.8) where the frame's numbers
      put it by DESIGN 2.3, 2.5 and 2.6, computed here: the road strip, its lines and kerb, the row
      separators and the parked cars (the scene line's parked) in every row; the axis's ticks (2.7); the
      cars (body, windows, red outline when hit, brake lights when braking, turned by psi), the hazard in
      its state's form (the moving one's arrow where and in the colour 2.6 gives), the ticks, the oncoming
      car, the AI's bar, the gap mark (green); every shape fully shown. Also, on the special frames here and
      on every frame in V13 (strip_problems): what the strip shows (cars, hazards, parked and oncoming
      cars) clipped to the row's rect 500..1250 x T+20..T+140 (2.3); 2.6's drawing order in each row (the
      strip and its lines, then what it shows, then the labels); nothing painted over a shape of the strip
      (at the middle of its box, inside the clip) but a later shape of the strip in its row or a label, nor
      over the road strip and its lines but what 2.6 draws after them (the lines over the strip, what the
      strip shows in the row, a label), at each of DESIGN 2.8's probe points, worked out here and required
      of the dump: the middle of each of the centre line's 24 dashes, every 30 px along the lane edge and
      the kerb (x 515 to 1235), the same x's on the strip at T+41, T+83 and T+122 (149 points a row; a
      cover narrower than 30 px between two points is not seen); a gap label at the middle of its mark's
      end bars
  V5  layout: no text under 18 px as rendered (its size times its scale on the sheet; no CSS transform);
      every text fully shown (opacity 1, visible) and nothing painted over it (the topmost element at
      the middle of each line); each text in the region its baseline gives (DESIGN 2.9), inside it
      (1 px); the regions where DESIGN 2.9 puts them; no two texts overlap (1 px; a status block counts
      as part of its text); x within 40..1790, y within 0..1080; no text crosses a tick line (0 px)
  V6  no outside resource: index.html names none (no http:, https:, ws: or ftp: anywhere but the SVG
      namespace, no protocol-relative string, no <link>, <img>, <script src>, @import, @font-face, no
      Image, Worker, .src or src/href set at run time; fetch only /info and /stream) and the page
      loaded nothing but this server's /info and /stream (and the browser's own request for this
      server's /favicon.ico, which headless Chrome lists on some starts; the page cannot name it), in
      the dumps and in real playback (V12)
  V7  p.file, as the DOM shows it, is "replay of " and the stream's file name
  V8  (builder 2) the place: x, y, anchor and class as DESIGN 2.4-2.7 and 5 (a tick label on the road at
      X(m), or 8 px past the label before it in its row when its box at X(m) would come within 8 px of
      that one's, worked out from the DOM's boxes); the size the class's, in the regular face; a text DESIGN
      gives a data-max (head.title 1250, top.left 210, the stats' values 165, the captions 510, the claims
      1640) carries that data-max, and is shrunk (to the class's size times max over its length at the
      class's size, floored, never below 18) only when its length at the class's size is over it, and set
      in the narrow face only when it is still over it at that size; each claim wraps (data-wrap) to at
      most two lines; the class's weight; the computed size equals the font-size attribute
  V9  (builder 2) the colour: the text's computed fill is the colour of the stream's attr; white on a
      red or amber block for block-red and block-amber, and no block otherwise; the block where gen5's
      result() puts it, as wide as DESIGN 2.6 says, around the whole word, fully painted
  V10 (builder 2) the end frame dumped alone (at=end) shows what the batch dump showed: each text's key,
      the text the DOM shows and its box
  V11 (builder 2) the pacing (DESIGN 2.10), at the default speed and at speed=4: played from the
      scene's start for a given wall time (the page's play=<ms> hook runs its playback clock at
      animation frames of 16 ms without waiting), the page shows the scene, the frame or the panel
      and the speed label that DESIGN 2.10's rule gives, worked out here from the stream's ticks and
      slow flags: just before and at the first slow frame, the end frame (held 4 s), the panel (30 s)
      and the next scene; after the last scene's panel the page stays there; at each point, the texts
      the DOM shows are that frame's or that panel's
  V12 real playback (viewer/headless.py live): the page loaded as a viewer loads it, running on its own
      requestAnimationFrame loop in real time, read through the DevTools protocol: each reading shows
      the frame its clock has reached with the stream's texts; the clock runs at the speed in effect
      (S: 1, 1/4, 1/20; 1/20 by itself while slow; DESIGN 2.10 worked out here, within 12% and 60 ms);
      after each Home (pressed while the page is far from the first frame) the first scene plays from its
      first frame, its clock at the speed in effect since the press (the page's clock read right after
      the key; the same tolerance), judged on the reading after it (A, C, E, G0); readings A to F and G0
      fall at the chosen speed (no slow frame reached) and G and H in the slow window, or the check fails;
      Space, Right, Left, H, PageDown and PageUp do what DESIGN 2.10 says; nothing loaded but
      /info and /stream. The wall clock only spaces the readings; nothing of it is put on screen
  V13 every frame of every scene (at=all, one page load a scene), read back from the DOM: its texts as
      V1 and its picture as V4, with V4's clip, drawing-order, topmost and gap-label checks (the dump gives
      each frame's shapes with their place in document order and what is topmost at their probe points,
      the clipPaths, and each text's key, place and x, which must cover every text the frame shows)
  V14 STOPPED's gap mark: no recorded scene has one (no vehicle of the five stands still, DESIGN 4.4), so
      a copy of the stream is made (build/viewer-test/<stream>-stopped.jsonl) in which one real running
      frame is given STOPPED's fields: of the first object scene (else the first scene whose hazard's
      radius tests/data/scenarios-equiv.txt gives), the frame where DESIGN 3.5's distance (from the
      vehicle's box to the hazard's circle, worked out from the frame's f, yf, psi, the hazard's x and y,
      its radius and src/common/fs_const.h's box) is the smallest, at least 0.1 m, in a row whose hazard
      is drawn and not hit and whose mark (2.6: the front plus that distance, to the mm below) ends at or
      before the hazard's near edge; each such row of it gets the word, "%.1f m short", the gap label
      "%.1f m" and veh.gap. A running frame, not a frame where the vehicle stands: the mark and label
      where a stop at that place would put them, among the frame's real texts and shapes. V14a: the copy
      is the stream under test line for line but that frame's, and that frame is the stream's with only
      those fields changed, each as 3.5 and 2.6 give it from the stream's own line, so the case cannot
      drift from the page's real input; V14b: the page draws it and every check of a special frame passes
      (V1 to V9, V4's gap mark and the gap label's place), with a gap mark and its label in each such row

Prints each check as "  ok:   ..." or "  FAIL: ...: <what was found>", then "viewer-test: N passed, M
failed" and PASS or FAIL. Exit 0 on pass, 1 on any failure, 2 when it cannot run (no stream, no
browser, headless.py ended with status 2). No check is skipped or loosened to make a run pass, and
nothing is retried.
  V15 the static replay page (tools/static_replay.py, PLAN.md decision 64): made from the stream in
      build/viewer-static/ and opened from the file with no server, it draws every frame of every scene (at=all)
      and every honesty panel as the served page does (the same dumps, apart from the page's origin and the
      resources it loaded), and loads nothing at all
"""
import bisect
import gzip
import json
import math
import os
import re
import subprocess
import sys
import urllib.parse

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HEADLESS = os.path.join(ROOT, "viewer", "headless.py")
PAGE = os.path.join(ROOT, "viewer", "index.html")

passed = failed = 0


def check(what, ok, got=None):
    global passed, failed
    if ok:
        passed += 1
        print("  ok:   " + what)
    else:
        failed += 1
        print("  FAIL: " + what + ("" if got is None else ": " + short(got)))


def short(v, n=600):
    s = v if isinstance(v, str) else repr(v)
    return s if len(s) <= n else s[:n] + " ..."


class CannotRun(Exception):
    pass


# ---- DESIGN.md's sheet (sections 2.1, 2.2, 2.4-2.7, 2.9) and panel (section 5) -------------------

COLOUR = {"ink": "#14202B", "muted": "#56636E", "magenta": "#A3157A", "green": "#1F7A3D",
          "amber": "#E0A100", "red": "#C4161C"}
BLOCK = {"block-red": "#C4161C", "block-amber": "#E0A100"}
WHITE = "#FFFFFF"
CLASS = {"title": (50, 700), "tag": (22, 400), "side": (30, 700), "note": (24, 400), "out": (36, 700),
         "stat": (26, 400), "statb": (26, 700)}
ROWT = [220, 420, 620, 820]
SPEEDS = (1, 4, 10, 20)
PCOLX = {"child": 700, "object": 830, "kill": 960, "ooc": 1090, "slip": 1220, "gust": 1350, "benign": 1480,
         "ph5": 1640, "ph3": 1790}
RATEX = {"child": 1600, "object": 1690, "phantom": 1790}

FIXED = {
    "head.scene": (150, 52, "start", "tag"), "head.title": (150, 108, "start", "title"),
    "head.seed": (1790, 52, "end", "tag"), "head.sim": (1790, 82, "end", "tag"),
    "head.common": (1790, 112, "end", "tag"),
    "top.left": (500, 165, "start", "tag"), "top.speed": (720, 165, "start", "tag"),
    "top.note": (1250, 198, "end", "tag"),
    "top.ai": (1030, 165, "end", "tag"), "top.due": (1250, 165, "end", "tag"),
    "top.run": (1280, 165, "start", "tag"), "top.rates": (1790, 165, "end", "tag"),
    "col.child": (1600, 198, "end", "tag"), "col.object": (1690, 198, "end", "tag"),
    "col.phantom": (1790, 198, "end", "tag"),
    "foot.left": (150, 1060, "start", "tag"), "foot.right": (1790, 1060, "end", "tag"),
    "p.head.scene": (150, 52, "start", "tag"), "p.head.title": (150, 108, "start", "title"),
    "p.head.src1": (1790, 52, "end", "tag"), "p.head.src2": (1790, 82, "end", "tag"),
    "p.file": (1790, 112, "end", "tag"),
    "p.head.failed": (560, 165, "start", "tag"), "p.head.phantom": (1790, 165, "end", "tag"),
    "p.runs.l": (150, 228, "start", "stat"),
    "p.foot.names": (150, 1020, "start", "tag"), "p.foot.left": (150, 1060, "start", "tag"),
    "p.foot.right": (1790, 1060, "end", "tag"),
}

SHEET_REGIONS = dict([("top", (40, 0, 1750, 140)), ("heads", (40, 140, 1750, 66))] +
                     [("row%d" % i, (40, T - 14, 1750, (1010 if i == 3 else T + 186) - (T - 14)))
                      for i, T in enumerate(ROWT)] +
                     [("axis", (40, 990, 1750, 45)), ("foot", (40, 1035, 1750, 45))])
PANEL_REGIONS = {"p.top": (40, 0, 1750, 140), "p.table": (40, 140, 1750, 320),
                 "p.claims": (40, 460, 1750, 540), "p.foot": (40, 1000, 1750, 80)}


def X(mm):
    """Along the road: mm from the window's origin to sheet x (DESIGN 2.3)."""
    return 500 + 15 * mm / 1000


def Y(T, mm):
    """Across the road: mm left of the lane's centre to sheet y, in the row whose top is T (DESIGN 2.3)."""
    return T + 83 - 12 * mm / 1000


def region_of(y, panel):
    """The region a text belongs to, by its baseline (DESIGN 2.9)."""
    if panel:
        return "p.top" if y < 140 else "p.table" if y < 460 else "p.claims" if y < 1000 else "p.foot"
    if y < 140:
        return "top"
    if y < 206:
        return "heads"
    for i, T in enumerate(ROWT):
        if y < (1010 if i == 3 else T + 186):
            return "row%d" % i
    return "axis" if y < 1035 else "foot"


def design_max(key):
    """The data-max DESIGN gives a key (2.4 head.title 1250, 2.5 top.left 210, 2.6 the stats' values 165 and the
    captions 510, 5.3 the claims 1640 with data-wrap), or None: DESIGN gives the others none, so they are drawn at
    their class's size."""
    if key == "head.title":
        return 1250
    if key == "top.left":
        return 210
    if re.fullmatch(r"v[0-3]\.s[1-3]\.v", key):
        return 165
    if re.fullmatch(r"v[0-3]\.cap[12]", key):
        return 510
    if re.fullmatch(r"p\.c\d+", key):
        return 1640
    return None


def size_problem(t, cls):
    """V8's size: None when the text's size, data-max, narrow face and lines are as DESIGN gives them, else what is
    wrong. A text DESIGN gives no data-max is drawn at its class's size in the regular face. A text with one carries
    DESIGN's value; it is shrunk (to Trimaran's measure(): the class's size times max over its length at the class's
    size, floored, never below 18) only when its length at its class's size is over the max, and set in the narrow
    face only when it is still over the max at that size. A claim (data-wrap) keeps its size and has at most two
    lines (5.3). The lengths are the DOM's (getComputedTextLength, in the regular face)."""
    size = CLASS[cls][0]
    k, dm = t["key"], design_max(t["key"])
    if dm is None:
        if t["size"] != size or t.get("narrow"):
            return "size %s%s, DESIGN gives it no data-max: %d" % (t["size"], " narrow" if t.get("narrow") else "", size)
        return None
    if t["max"] is None or not near(t["max"], dm):
        return "data-max %s, DESIGN %d" % (t["max"], dm)
    if re.fullmatch(r"p\.c\d+", k):
        if not t.get("wrap") or t["size"] != size or t.get("narrow") or not 1 <= t.get("lines", 0) <= 2:
            return "wrap %s size %s narrow %s lines %s; DESIGN 5.3: data-wrap, %d, at most two lines" % (
                t.get("wrap"), t["size"], t.get("narrow"), t.get("lines"), size)
        return None
    wc, ws = t.get("wcls"), t.get("wsize")
    if wc is None or ws is None:
        return "no length at the class's size in the dump"
    if wc <= dm:
        if t["size"] != size or t.get("narrow"):
            return "size %s%s, but %.1f long at %d, within its data-max %d" % (
                t["size"], " narrow" if t.get("narrow") else "", wc, size, dm)
        return None
    want = max(18, math.floor(size * dm / wc))
    if t["size"] != want or bool(t.get("narrow")) != (ws > dm):
        return "size %s%s; %.1f long at %d over its data-max %d: size %d, %s (%.1f long at that size)" % (
            t["size"], " narrow" if t.get("narrow") else "", wc, size, dm, want,
            "narrow" if ws > dm else "not narrow", ws)
    return None


def tick_label_x(texts, fr):
    """DESIGN 2.6: key -> the x each tick label on the road must have, from the boxes the DOM gives (the labels of a
    row in the stream's order; the first at X(m); each later one at X(m), unless its box there would come within
    8 px of the one before's, then 8 px past that one's end: prev_end + 8 + w/2)."""
    byk = {t["key"]: t for t in texts}
    want = {}
    for i, veh in enumerate((fr or {}).get("veh") or []):
        prev = None
        for m, kind in veh.get("ticks") or []:
            if kind == "seen":
                continue
            key = "v%d.tick.%s" % (i, kind)
            t = byk.get(key)
            ub = t and (t.get("ub") or t.get("ubox"))
            if not ub or t.get("x") is None:
                continue
            off, w = ub[0] - float(t["x"]), ub[2]
            bx = X(m) + off
            if prev is not None and bx < prev[0] + prev[2] + 8 and prev[0] < bx + w + 8:
                want[key] = prev[0] + prev[2] + 8 + w / 2
            else:
                want[key] = X(m)
            prev = ub
    return want


def claims_order(panel):
    keys = [k for k in panel if re.fullmatch(r"p\.c\d+", k)]
    return sorted(keys, key=lambda k: int(k[3:]))


def place(key, attr, fr, panel, lines=None):
    """(x, y, anchor, class) for a key, by DESIGN 2.4-2.7 and 5. x is ("tick", X(m)) for a tick label on the
    road (T+52); V8 takes its exact x from tick_label_x(): X(m), or 8 px past the label before it when their
    boxes would come within 8 px (2.6). The row-0 "seen" label is at exactly X(m). None for a key DESIGN does
    not place. lines: the number of lines each claim was wrapped to, as the DOM shows it (DESIGN 5.3 flows the
    claims by it)."""
    if key in FIXED:
        return FIXED[key]
    m = re.fullmatch(r"axis\.(\d+)", key)
    if m:
        return (X(int(m.group(1)) * 1000), 1018, "middle", "tag")
    m = re.fullmatch(r"p\.col\.(\w+)", key)
    if m and m.group(1) in PCOLX:
        return (PCOLX[m.group(1)], 198, "end", "tag")
    m = re.fullmatch(r"p\.runs\.(\w+)", key)
    if m and m.group(1) in PCOLX:
        return (PCOLX[m.group(1)], 228, "end", "tag")
    m = re.fullmatch(r"p\.v([0-3])\.(\w+)", key)
    if m:
        i, c = int(m.group(1)), m.group(2)
        y = 278 + 48 * i
        if c == "name":
            return (150, y, "start", "side")
        if c in PCOLX:
            return (PCOLX[c], y, "end", "statb" if i == 3 or attr == "red" else "stat")
        return None
    if re.fullmatch(r"p\.c\d+", key) and panel is not None:
        order = claims_order(panel)
        if key not in order:
            return None
        # DESIGN 5.3: the first at 490, each next 48 below the last line of the one before (1.15 em a line)
        y = 490
        for k in order[:order.index(key)]:
            y += 1.15 * 24 * ((lines or {}).get(k, 1) - 1) + 48
        return (150, y, "start", "note")
    m = re.fullmatch(r"v([0-3])\.(.+)", key)
    if not m:
        return None
    i, rest = int(m.group(1)), m.group(2)
    T = ROWT[i]
    if rest == "name":
        return (150, T + 40, "start", "side")
    if rest == "note":
        return (150, T + 74, "start", "note")
    s = re.fullmatch(r"s([1-3])\.([lv])", rest)
    if s:
        return (150 if s.group(2) == "l" else 330, T + 112 + 30 * (int(s.group(1)) - 1), "start",
                "stat" if s.group(2) == "l" else "statb")
    if rest == "word":
        return (1294 if attr in BLOCK else 1280, T + 80, "start", "out")
    if rest == "detail":
        return (1280, T + 122, "start", "statb")
    if rest in ("cap1", "cap2"):
        return (1280, T + (152 if rest == "cap1" else 178), "start", "tag")
    r = re.fullmatch(r"rate\.(child|object|phantom)", rest)
    if r:
        return (RATEX[r.group(1)], T + 40, "end", "statb" if i == 3 or attr == "red" else "stat")
    vehs = (fr or {}).get("veh") or []
    t = re.fullmatch(r"tick\.(\w+)", rest)
    if t and i < len(vehs):
        veh = vehs[i]
        ms = [mm for mm, kind in veh.get("ticks", []) if kind == t.group(1)]
        if len(ms) != 1:
            return None
        if t.group(1) == "seen":
            return (X(ms[0]), T + 166, "middle", "tag")
        return (("tick", X(ms[0])), T + 52, "middle", "tag")
    if rest == "gap" and i < len(vehs):
        veh = vehs[i]
        if "gap" not in veh or "f" not in veh:
            return None
        # DESIGN 2.6: at the middle of the mark from X(f) to X(gap) (gen5's gap_mark place, from X(f)+2 to
        # X(gap)-9, is the retired rule)
        return ((X(veh["f"]) + X(veh["gap"])) / 2, T + 52, "middle", "tag")
    return None


# ---- The stream ---------------------------------------------------------------------------------

def read_stream(path):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rb") as f:
        text = f.read().decode("utf-8")
    scenes = []
    for line in text.split("\n"):
        if not line.startswith("{"):
            continue
        r = json.loads(line)
        if r.get("t") == "scene":
            scenes.append({"rec": r, "frames": [], "events": []})
        elif scenes and r.get("t") == "frame":
            scenes[-1]["frames"].append(r)
        elif scenes and r.get("t") == "event":
            scenes[-1]["events"].append(r)
    return scenes


def frame_at(frames, tick):
    """The frame the page shows at a tick: the last frame whose tick has been reached."""
    best = None
    for fr in frames:
        if fr["tick"] <= tick:
            best = fr
    return best


def special_frames(sc):
    """{frame number: [why it is special]} for a scene (DESIGN 6.2)."""
    frames, ev = sc["frames"], sc["events"]
    want = [(frames[0]["tick"], "first frame")]
    seen = [e["tick"] for e in ev if e.get("type") == "hazard.seen"]
    if seen:
        want.append((min(seen), "first hazard.seen"))
        want.append((min(seen) + 120, "running, first hazard.seen +120 ticks"))
    for e in ev:
        ty = e.get("type")
        if ty in ("react", "steer.first", "brake.first", "hard.start", "stop.start", "end"):
            want.append((e["tick"], "%s v%s" % (ty, e.get("veh"))))
        elif ty in ("ai.killed", "ai.restart", "ai.first", "slow.start", "slow.end", "show.end"):
            want.append((e["tick"], ty))
        elif ty == "mode" and e.get("veh") == 3:
            want.append((e["tick"], "mode %s v3" % e.get("mode")))
    found = {}
    for tick, why in want:
        fr = frame_at(frames, tick)
        if fr is not None:
            found.setdefault(fr["n"], []).append(why)
    return found


def frame_numbered(sc, n):
    for fr in sc["frames"]:
        if fr["n"] == n:
            return fr
    return None


def end_frame(sc):
    ends = [fr for fr in sc["frames"] if fr.get("why") == "end"]
    return ends[-1] if ends else None


def speed_in_effect(labels, fr, speed):
    offered = [d for d in SPEEDS if "speed.%d" % d in labels]
    chosen = speed if speed in offered else 1
    if fr.get("slow") == 1 and chosen < 20 and 20 in offered:
        return 20
    return chosen


def expected_sheet(sc, fr, speed):
    """key -> [text, attr]: every text the sheet must draw for this frame (V1)."""
    L = sc["rec"]["labels"]
    exp = {k: v for k, v in L.items() if not k.startswith("speed.") and not k.startswith("tick.")}
    exp.update(fr.get("texts", {}))
    for i, veh in enumerate(fr.get("veh", [])):
        for _, kind in veh.get("ticks", []):
            if kind == "seen" and i != 0:
                continue
            exp["v%d.tick.%s" % (i, kind)] = L.get("tick." + kind, ["<no label tick.%s in the scene line>" % kind,
                                                                     "none"])
    if fr.get("why") != "end":
        d = speed_in_effect(L, fr, speed)
        exp["top.speed"] = L.get("speed.%d" % d, ["<no label speed.%d in the scene line>" % d, "none"])
    return exp


def expected_panel(sc, stream):
    exp = dict(sc["rec"].get("panel", {}))
    exp["p.file"] = ["replay of " + os.path.basename(stream), "muted"]
    return exp


# ---- The page, drawn headless -------------------------------------------------------------------

def dump(stream, scene, at, speed=None):
    args = [sys.executable, "-B", HEADLESS, "dump", stream, str(scene), at]
    if speed is not None:
        args.append(str(speed))
    r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode == 2:
        raise CannotRun(r.stderr.strip() or "headless.py ended with status 2")
    if r.returncode != 0:
        return None, r.stderr.strip() or "headless.py ended with status %d" % r.returncode
    try:
        return json.loads(r.stdout), None
    except ValueError as e:
        return None, "the dump is not JSON (%s): %s" % (e, short(r.stdout, 300))


def hexcolour(css):
    """'rgb(20, 32, 43)' or '#14202b' -> '#14202B'; anything else as it is."""
    if css is None:
        return None
    m = re.fullmatch(r"\s*rgba?\(\s*(\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\s*\)\s*", css)
    if m:
        if m.group(4) is not None and float(m.group(4)) == 0:
            return "transparent"
        return "#%02X%02X%02X" % tuple(int(g) for g in m.group(1, 2, 3))
    m = re.fullmatch(r"\s*#([0-9a-fA-F]{6})\s*", css)
    return "#" + m.group(1).upper() if m else css


def overlap(a, b, slack=1.0):
    return (a[0] + slack < b[0] + b[2] and b[0] + slack < a[0] + a[2] and
            a[1] + slack < b[1] + b[3] and b[1] + slack < a[1] + a[3])


def inside(a, b, slack=1.0):
    return (a[0] >= b[0] - slack and a[1] >= b[1] - slack and
            a[0] + a[2] <= b[0] + b[2] + slack and a[1] + a[3] <= b[1] + b[3] + slack)


def near(a, b, tol=0.01):
    return a is not None and b is not None and abs(float(a) - float(b)) <= tol


# ---- The checks ---------------------------------------------------------------------------------

def dom_texts(d):
    """key -> the text the DOM shows (lines of a wrapped text joined by a space): what is on the sheet. The
    page's own record of what it meant to draw (d["drawn"]) is never the truth of a check."""
    return {t["key"]: t["s"] for t in d["layout"]["texts"] if t["key"]}


def check_texts(what, exp, d, sc, fr, panel):
    """V1, V2, V8, V9 for one drawing."""
    texts = d["layout"]["texts"]
    drawn = dom_texts(d)
    keys = [t["key"] for t in texts]
    nokey = [t["s"] for t in texts if not t["key"]]
    check("%s: V2 every drawn text has a key" % what, not nokey, nokey)
    twice = sorted(set(k for k in keys if k and keys.count(k) > 1))
    check("%s: V2 no key drawn twice" % what, not twice, twice)
    missing = sorted(set(exp) - set(keys))
    extra = sorted(set(k for k in keys if k) - set(exp))
    check("%s: V1 every text of the stream drawn (%d)" % (what, len(exp)), not missing, missing)
    check("%s: V1 nothing drawn that the stream does not give" % what, not extra, extra)
    wrong = [(k, drawn.get(k), exp[k][0]) for k in sorted(exp) if k in drawn and drawn.get(k) != exp[k][0]]
    check("%s: V1 each text the DOM shows as the stream gives it, character for character" % what, not wrong,
          ["%s shows %r, the stream %r" % w for w in wrong])
    for k in ("head.common", "p.c7"):
        if k in exp:
            check("%s: V1 the how-common line %s %r as the stream gives it" % (what, k, exp[k][0]),
                  drawn.get(k) == exp[k][0], drawn.get(k))
    rates = sorted(k for k in exp if re.fullmatch(r"(p\.)?v[0-3]\.(rate\.\w+|child|object|kill|ooc|slip|gust|benign|ph5|ph3)", k))
    if rates:
        bad = [(k, drawn.get(k), exp[k][0]) for k in rates if drawn.get(k) != exp[k][0]]
        check("%s: V1 the %d RESULTS-3 rates as the stream gives them" % (what, len(rates)), not bad, bad)
    # V8: the place, class, size and weight
    misplaced = []
    tickx = tick_label_x(texts, fr)
    for t in texts:
        k = t["key"]
        if k not in exp:
            continue
        attr = exp[k][1]
        p = place(k, attr, fr, sc["rec"].get("panel") if panel else None,
                  {t_["key"]: t_.get("lines", 1) for t_ in texts})
        if p is None:
            misplaced.append("%s: DESIGN.md gives it no place" % k)
            continue
        x, y, anchor, cls = p
        if isinstance(x, tuple):
            want_x = tickx.get(k)
            xok = near(t["x"], want_x)
            xs = "%s (X(m) %g, DESIGN 2.6's separation from the boxes)" % (
                "%g" % want_x if want_x is not None else "? (no box)", x[1])
        else:
            xok = near(t["x"], x)
            xs = "%g" % x
        size, weight = CLASS[cls]
        sz = size_problem(t, cls) if cls in CLASS else "class %r" % cls
        if not (xok and near(t["y"], y) and t["anchor"] == anchor and t["cls"] == cls and sz is None and
                t["weight"] == weight and near(t["csize"], t["size"])):
            misplaced.append("%s at (%s, %s) %s %s %s/%s (computed %s), DESIGN: (%s, %g) %s %s %d/%d%s" % (
                k, t["x"], t["y"], t["anchor"], t["cls"], t["size"], t["weight"], t["csize"], xs, y, anchor, cls,
                size, weight, "" if sz is None else "; size: " + sz))
    check("%s: V8 each text at its place, class, size and weight (DESIGN 2, 5)" % what, not misplaced, misplaced)
    # V9: the colour
    wrongc = []
    for t in texts:
        k = t["key"]
        if k not in exp:
            continue
        attr = exp[k][1]
        if attr in BLOCK:
            want_fill, want_block = WHITE, BLOCK[attr]
        else:
            want_fill, want_block = COLOUR.get(attr, "<attr %r has no colour>" % attr), None
        fill, block = hexcolour(t["fill"]), hexcolour(t["block"])
        if fill != want_fill or block != want_block:
            wrongc.append("%s %r: fill %s block %s, for %r: fill %s block %s" % (k, t["s"], fill, block, attr,
                                                                                    want_fill, want_block))
    check("%s: V9 each text in the colour of its attr" % what, not wrongc, wrongc)
    # V9: a status block where gen5's result() puts it, as wide as the frames' (0.68 * 36 * letters + 30, never
    # narrower than the text + 28), under the whole word, fully painted
    badb = []
    for t in texts:
        k = t["key"]
        if k not in exp or exp[k][1] not in BLOCK:
            continue
        b, tb = t.get("blk"), t.get("tbox")
        m = re.fullmatch(r"v([0-3])\.word", k)
        if b is None or tb is None or m is None:
            badb.append("%s: no block geometry" % k)
            continue
        T = ROWT[int(m.group(1))]
        want_w = max(0.68 * 36 * len(t["s"]) + 30, tb[2] + 28)
        bx = b["box"]
        if not (near(b["x"], 1280) and near(b["y"], T + 44) and near(b["h"], 48) and abs(b["w"] - want_w) <= 1.0 and
                b["w"] >= 0.68 * 36 * len(t["s"]) + 30 - 0.01 and
                bx[0] <= tb[0] - 10 and bx[0] + bx[2] >= tb[0] + tb[2] + 10 and bx[1] <= tb[1] and
                bx[1] + bx[3] >= tb[1] + tb[3] and b.get("alpha") == 1 and b.get("vis")):
            badb.append("%s %r: block x %s y %s w %s h %s (box %s, alpha %s), text box %s; DESIGN 2.6: x 1280, y %d, "
                        "w %.1f, h 48, around the text" % (k, t["s"], b["x"], b["y"], b["w"], b["h"], bx, b.get("alpha"),
                                                          tb, T + 44, want_w))
    check("%s: V9 each status block as gen5's result() draws it, around its word" % what, not badb, badb)


def check_layout(what, d, panel):
    """V5 for one drawing."""
    lay = d["layout"]
    texts = lay["texts"]
    # the size as rendered: the attribute's size times how the text is scaled on the sheet (its box on the
    # sheet against its box in its own units); no transform on a text at all
    def scale(t):
        return t["tbox"][3] / t["ubox"][3] if t.get("tbox") and t.get("ubox") and t["ubox"][3] else None
    small = [(t["key"], t["size"], t["csize"], scale(t), t.get("css")) for t in texts
             if t["size"] is None or t["size"] < 18 or t["csize"] is None or t["csize"] < 18 or scale(t) is None or
             abs(scale(t) - 1) > 0.02 or t["size"] * scale(t) < 18 or t.get("css") not in ("none", None)]
    check("%s: V5 no text under 18 px as rendered (its size, and no scaling on the sheet)" % what, not small, small)
    hidden = [(t["key"], t.get("alpha"), t.get("vis")) for t in texts if t.get("alpha") != 1 or t.get("vis") is not True]
    check("%s: V5 every text fully shown (opacity 1, visible, displayed)" % what, not hidden, hidden)
    under = [(t["key"], t["s"]) for t in texts if t.get("top") is not True]
    check("%s: V5 nothing painted over a text (it is the topmost element at the middle of each of its lines)" % what,
          not under, under)
    want = PANEL_REGIONS if panel else SHEET_REGIONS
    boxes = lay["boxes"]
    badr = [(r, boxes.get(r), b) for r, b in want.items()
            if r not in boxes or any(abs(boxes[r][j] - b[j]) > 0.5 for j in range(4))]
    check("%s: V5 the regions where DESIGN 2.9 puts them" % what, not badr, badr)
    wrongr = [(t["key"], t["in"], region_of(float(t["y"]), panel)) for t in texts
              if t["y"] is None or t["in"] != region_of(float(t["y"]), panel)]
    check("%s: V5 each text in the region of its baseline" % what, not wrongr, wrongr)
    out = [(t["key"], t["s"], t["box"], t["in"]) for t in texts
           if t["in"] not in boxes or not inside(t["box"], boxes[t["in"]])]
    check("%s: V5 no text leaves its region" % what, not out, out)
    both = [(a["key"], b["key"]) for i, a in enumerate(texts) for b in texts[i + 1:] if overlap(a["box"], b["box"])]
    check("%s: V5 no two texts overlap" % what, not both, both)
    past = [(t["key"], t["box"]) for t in texts
            if t["box"][0] < 40 - 1 or t["box"][0] + t["box"][2] > 1790 + 1 or
            t["box"][1] < 0 - 1 or t["box"][1] + t["box"][3] > 1080 + 1]
    check("%s: V5 no text past the margins (x 40 to 1790, y 0 to 1080)" % what, not past, past)
    cross = [(t["key"], l["box"]) for t in texts for l in lay.get("lines", []) if overlap(t["box"], l["box"], 0)]
    check("%s: V5 no text crosses a tick line" % what, not cross, cross)


PARK, PANEL_FILL = "#AFB9C1", "#F8FAFB"
PARKW, ROADC, RULEC = "#97A2AB", "#D3DAE0", "#C9D2D9"
TICKC = {"seen": COLOUR["muted"], "brake": COLOUR["magenta"], "phantom": COLOUR["amber"], "stop": COLOUR["magenta"]}
# DESIGN 2.6's drawing order in a row: the road strip's furniture first, then what the strip shows (clipped to it,
# 2.3), then the labels
FURNITURE = {"road", "road-centre", "road-edge", "kerb", "sep"}
CONTENT = {"park", "park-window", "onc", "onc-window", "tick", "car-body", "car-window", "car-brake", "hz-ring",
           "hz-body", "hz-head", "hz-arrow", "gap"}
CLIPPED = {"park", "park-window", "onc", "onc-window", "car-body", "car-window", "car-brake", "hz-ring", "hz-body",
           "hz-head", "hz-arrow"}
SHAPES = {"ai-frame", "ai-fill", "axis-tick"} | FURNITURE | CONTENT


def graphics_problems(fr, shapes, parked=None):
    """V4: the shapes in the DOM (data-g) against the frame's numbers, placed by DESIGN 2.3, 2.5 and 2.6, computed
    here from the frame (never from the page): each vehicle where its f, yf and psi put it, its red outline
    exactly when hit, brake lights exactly when brk; the hazard where its x and y put it, in its state's form; the
    strip's ticks; the oncoming car; the AI's bar; the gap mark. Returns the problems."""
    bad = []

    def num(sh, k):
        try:
            return float(sh["a"][k])
        except (KeyError, TypeError, ValueError):
            return None

    def eq(a, b, tol=1e-6):
        return a is not None and abs(a - b) <= tol

    def rects(lst):
        return sorted((num(r, "x"), num(r, "y"), num(r, "width"), num(r, "height")) for r in lst)

    def same_rects(got, want):
        return len(got) == len(want) and all(all(eq(a, b) for a, b in zip(g, w)) for g, w in zip(got, sorted(want)))

    by = {}
    for sh in shapes:
        by.setdefault((sh.get("g"), sh.get("row")), []).append(sh)
        if sh.get("g") not in SHAPES:
            bad.append(("a shape DESIGN does not draw", sh.get("g")))
        if sh.get("alpha") != 1 or sh.get("galpha") != 1 or sh.get("vis") is not True or sh.get("css") not in ("none", None):
            bad.append(("%s row %s not fully shown" % (sh.get("g"), sh.get("row")), sh.get("alpha"), sh.get("galpha"),
                        sh.get("vis"), sh.get("css")))
    vehs = fr.get("veh", [])
    rows = {row for (g, row) in by if row is not None and g not in FURNITURE and g not in ("park", "park-window")}
    if rows - set(range(len(vehs))):
        bad.append(("shapes in rows the frame has no vehicle for", sorted(rows - set(range(len(vehs))))))
    for sh in shapes:
        if sh.get("g") not in ("car-body", "car-window", "car-brake") and sh.get("transform") is not None:
            bad.append(("%s row %s in a transformed group" % (sh.get("g"), sh.get("row")), sh.get("transform")))

    def lines_ok(lst, want):
        """each line (x1, y1, x2, y2, stroke, width, dasharray) of want drawn exactly once, and nothing else"""
        def key(t):
            return tuple(round(v, 3) if isinstance(v, (int, float)) else -1e9 for v in t[:4])
        got = sorted(((num(l, "x1"), num(l, "y1"), num(l, "x2"), num(l, "y2"), hexcolour(l["stroke"]),
                       num(l, "stroke-width"), l["a"].get("stroke-dasharray")) for l in lst), key=key)
        want = sorted(want, key=key)
        return len(got) == len(want) and all(all(eq(a, b) for a, b in zip(g[:4], w[:4])) and g[4:5] == w[4:5] and
                                             eq(g[5], w[5]) and g[6] == w[6] for g, w in zip(got, want))

    # the road strip's furniture, in every row (DESIGN 2.6): the strip, its lines and kerb, the separators
    for i, T in enumerate(ROWT):
        road = by.get(("road", i), [])
        if not same_rects(rects(road), [(500, T + 20, 750, 120)]) or any(hexcolour(r["fill"]) != ROADC for r in road):
            bad.append(("row %d: the road strip" % i, [(r["a"], r["fill"]) for r in road]))
        for g, want in (("road-centre", (500, T + 62, 1250, T + 62, "#FFFFFF", 3, "18 14")),
                        ("road-edge", (500, T + 104, 1250, T + 104, "#FFFFFF", 1.5, None)),
                        ("kerb", (500, T + 140, 1250, T + 140, COLOUR["muted"], 3, None))):
            if not lines_ok(by.get((g, i), []), [want]):
                bad.append(("row %d: the %s" % (i, g), [(l["a"], l["stroke"]) for l in by.get((g, i), [])], want))
        sep = by.get(("sep", i), [])
        if not lines_ok(sep, [(150, T - 14, 1790, T - 14, RULEC, 1.5, None)] if i else []):
            bad.append(("row %d: the separator" % i, [(l["a"], l["stroke"]) for l in sep]))
        # the parked cars (scene line parked; DESIGN 2.6's formulas), in every row
        pk, pw = by.get(("park", i), []), by.get(("park-window", i), [])
        if parked is not None:
            wb, ww = [], []
            for x0, x1, y0, y1 in parked:
                w, h = X(x1) - X(x0), Y(T, y0) - Y(T, y1)
                wb.append((X(x0), Y(T, y1), w, h))
                if w > 50:
                    ww.append((X(x1) - 22, Y(T, y1) + 3, 9, h - 6))
            if not same_rects(rects(pk), wb) or any(hexcolour(p["fill"]) != PARK or not eq(num(p, "rx"), 6) for p in pk):
                bad.append(("row %d: the parked cars" % i, [(p["a"], p["fill"]) for p in pk], wb))
            if not same_rects(rects(pw), ww) or any(hexcolour(p["fill"]) != PARKW or not eq(num(p, "rx"), 2) for p in pw):
                bad.append(("row %d: the parked cars' windows" % i, [(p["a"], p["fill"]) for p in pw], ww))
    # the axis's ticks (DESIGN 2.7): X(m) from 984 to 994, MUTED, width 1.5, for m = 0, 10, ..., 50
    ax = by.get(("axis-tick", None), [])
    if not lines_ok(ax, [(X(m * 1000), 984, X(m * 1000), 994, COLOUR["muted"], 1.5, None) for m in range(0, 51, 10)]):
        bad.append(("the axis's ticks", [(l["a"], l["stroke"]) for l in ax]))
    for i, v in enumerate(vehs):
        T = ROWT[i]
        try:
            xf, yc, deg = X(v["f"]), Y(T, v["yf"]), -0.8 * (v["psi"] / 1000) * 180 / math.pi
        except (KeyError, TypeError):
            bad.append(("row %d: the frame has no f, yf, psi" % i,))
            continue
        body = by.get(("car-body", i), [])
        if len(body) != 1:
            bad.append(("row %d: %d car bodies" % (i, len(body)),))
        else:
            b = body[0]
            hit = v.get("hit") == 1
            m = re.fullmatch(r"rotate\(([-\d.e+]+) ([-\d.e+]+) ([-\d.e+]+)\)", b.get("transform") or "")
            if not same_rects(rects(body), [(xf - 69, yc - 13, 69, 26)]) or hexcolour(b["fill"]) != COLOUR["ink"]:
                bad.append(("row %d: the car's body" % i, b["a"], b["fill"], "DESIGN: %r ink" % ((xf - 69, yc - 13, 69, 26),)))
            if hit != (hexcolour(b["stroke"]) == COLOUR["red"] and eq(num(b, "stroke-width"), 3)) or \
                    (not hit and b["stroke"] != "none"):
                bad.append(("row %d: the red outline exactly when hit" % i, b["stroke"], hit))
            if not m or not (eq(float(m.group(1)), deg, 1e-9) and eq(float(m.group(2)), xf) and eq(float(m.group(3)), yc)):
                bad.append(("row %d: turned by its heading" % i, b.get("transform"), "rotate(%r %r %r)" % (deg, xf, yc)))
        wins = by.get(("car-window", i), [])
        if not same_rects(rects(wins), [(xf - 23, yc - 10, 10, 20), (xf - 61, yc - 9, 6, 18)]) or \
                any(hexcolour(w["fill"]) != COLOUR["muted"] for w in wins):
            bad.append(("row %d: the car's windows" % i, [w["a"] for w in wins]))
        brk = by.get(("car-brake", i), [])
        want = [(xf - 72, yc - 12, 5, 7), (xf - 72, yc + 5, 5, 7)] if v.get("brk") == 1 else []
        if not same_rects(rects(brk), want) or any(hexcolour(w["fill"]) != COLOUR["magenta"] for w in brk):
            bad.append(("row %d: brake lights exactly when brk" % i, [w["a"] for w in brk], v.get("brk")))
        # the hazard
        hz = (v.get("hz") or [[None, 0, 0, 0]])[0]
        kind, st = hz[0], hz[3]
        parts = {g: by.get((g, i), []) for g in ("hz-ring", "hz-body", "hz-head", "hz-arrow")}
        if not st:
            if any(parts.values()):
                bad.append(("row %d: a hazard drawn where the frame has none" % i, {g: len(x) for g, x in parts.items()}))
        else:
            cx, cy = X(hz[1]), Y(T, hz[2])
            fill = COLOUR["red"] if st == 3 else COLOUR["amber"]
            bd = parts["hz-body"]
            if kind == "object":
                okb = same_rects(rects(bd), [(cx - 9, cy - 9, 18, 18)]) and not parts["hz-head"]
            else:
                rx, ry, r = (7.2, 5.1, 3.7) if kind == "child" else (8.5, 6, 4.3)
                hd = parts["hz-head"]
                okb = (len(bd) == 1 and bd[0]["tag"] == "ellipse" and eq(num(bd[0], "cx"), cx) and eq(num(bd[0], "cy"), cy)
                       and eq(num(bd[0], "rx"), rx) and eq(num(bd[0], "ry"), ry) and len(hd) == 1 and
                       eq(num(hd[0], "cx"), cx) and eq(num(hd[0], "cy"), cy) and eq(num(hd[0], "r"), r) and
                       hexcolour(hd[0]["fill"]) == COLOUR["ink"])
            if not okb or any(hexcolour(x["fill"]) != fill for x in bd):
                bad.append(("row %d: the %s at (%r, %r), state %r" % (i, kind, cx, cy, st), [x["a"] for x in bd],
                            [x["fill"] for x in bd]))
            ring = parts["hz-ring"]
            if (st == 3) != (len(ring) == 1) or (ring and not (eq(num(ring[0], "cx"), cx) and eq(num(ring[0], "cy"), cy) and
                                                              eq(num(ring[0], "r"), 17) and
                                                              hexcolour(ring[0]["stroke"]) == COLOUR["red"])):
                bad.append(("row %d: the red ring exactly when hit" % i, [x["a"] for x in ring], st))
            arrow = parts["hz-arrow"]
            if st == 2:
                # DESIGN 2.6: an AMBER arrow up from y-10 to y-30, width 3, with a triangle tip at y-37 (gen5's person())
                al = [a for a in arrow if a["tag"] == "line"]
                ap = [a for a in arrow if a["tag"] == "polygon"]
                try:
                    pts = [float(p) for p in re.split(r"[\s,]+", (ap[0]["a"].get("points") or "").strip())] if ap else []
                except ValueError:
                    pts = []
                want_pts = [cx - 6, cy - 27, cx + 6, cy - 27, cx, cy - 37]
                if not (len(arrow) == 2 and lines_ok(al, [(cx, cy - 10, cx, cy - 30, COLOUR["amber"], 3, None)]) and
                        len(ap) == 1 and len(pts) == 6 and all(eq(a, b) for a, b in zip(pts, want_pts)) and
                        hexcolour(ap[0]["fill"]) == COLOUR["amber"]):
                    bad.append(("row %d: the arrow of the moving %s at (%r, %r)" % (i, kind, cx, cy),
                                [(a["tag"], a["a"], a["fill"], a["stroke"]) for a in arrow]))
            elif arrow:
                bad.append(("row %d: the arrow exactly when moving" % i, len(arrow), st))
        # the strip's ticks, in the stream's order
        ticks = by.get(("tick", i), [])
        want = v.get("ticks") or []
        if [t.get("kind") for t in ticks] != [k for _, k in want] or not all(
                eq(num(t, "x1"), X(m)) and eq(num(t, "x2"), X(m)) and eq(num(t, "y1"), T + 64) and
                eq(num(t, "y2"), T + 102) and hexcolour(t["stroke"]) == TICKC.get(k) and
                (t["a"].get("stroke-dasharray") == "5 4") == (k == "seen") for t, (m, k) in zip(ticks, want)):
            bad.append(("row %d: the ticks" % i, [(t.get("kind"), t["a"].get("x1")) for t in ticks], want))
        # the oncoming car
        onc, ow = by.get(("onc", i), []), by.get(("onc-window", i), [])
        if "onc" in v:
            xo, yo = X(v["onc"]), Y(T, 4400)
            if not (same_rects(rects(onc), [(xo, yo, 67.5, 21.6)]) and same_rects(rects(ow), [(xo + 10, yo + 3, 10, 15.6)])
                    and hexcolour(onc[0]["fill"]) == COLOUR["muted"] and hexcolour(ow[0]["fill"]) == PARK):
                bad.append(("row %d: the oncoming car" % i, [x["a"] for x in onc], (xo, yo)))
        elif onc or ow:
            bad.append(("row %d: an oncoming car the frame does not have" % i,))
        # the gap mark (STOPPED)
        gap = by.get(("gap", i), [])
        if "gap" in v:
            # DESIGN 2.6: a green line width 2.5 from X(f) to X(gap) at T+83, with end bars of +-7
            a, b_ = X(v["f"]), X(v["gap"])
            g_ = COLOUR["green"]
            if not lines_ok(gap, [(a, T + 83, b_, T + 83, g_, 2.5, None), (a, T + 76, a, T + 90, g_, 2.5, None),
                                  (b_, T + 76, b_, T + 90, g_, 2.5, None)]):
                bad.append(("row %d: the gap mark from the front to the gap, green" % i,
                            [(g["a"], g["stroke"]) for g in gap], (a, b_)))
        elif gap:
            bad.append(("row %d: a gap mark the frame does not have" % i,))
    # the AI's bar
    fa, ff = by.get(("ai-frame", None), []), by.get(("ai-fill", None), [])
    if "top.ai" in fr.get("texts", {}):
        nums = fr.get("nums", {})
        okf = same_rects(rects(fa), [(1042, 151, 110, 16)]) and hexcolour(fa[0]["fill"]) == PANEL_FILL and \
            (fa[0]["a"].get("stroke-dasharray") == "5 4") == (nums.get("ai_out") == 1)
        okl = same_rects(rects(ff), [(1042, 151, 110 * nums.get("ai_bar", -1) / 1000, 16)]) and \
            hexcolour(ff[0]["fill"]) == COLOUR["muted"]
        if not (okf and okl):
            bad.append(("the AI's bar (dashed exactly when ai_out, filled to ai_bar)", [x["a"] for x in fa + ff], nums))
    elif fa or ff:
        bad.append(("an AI bar on a frame with no top.ai",))
    return bad


ROADLINE_Y = {"road-centre": 62, "road-edge": 104, "kerb": 140}


def furniture_probes(g, T):
    """DESIGN 2.8's probe points on the road furniture shape g of the row whose top is T, worked out here from DESIGN
    2.6's geometry (never from the page): the dashed centre line (500..1250 at T+62, "18 14"), the middle of each of
    its 24 dashes as drawn (the last one cut at 1250); the lane edge and the kerb, every 30 px from 515 to 1235; the
    strip (500..1250 x T+20..T+140), the same x's at the middles between its top, its two lines and its bottom (T+41,
    T+83, T+122), so on neither line."""
    xs = [515 + 30 * k for k in range(25)]
    if g == "road-centre":
        return [(500 + (s + min(s + 18, 750)) / 2, T + 62) for s in range(0, 750, 32)]
    if g == "road":
        return [(x, T + y) for y in (41, 83, 122) for x in xs]
    return [(x, T + ROADLINE_Y[g]) for x in xs]


def strip_problems(fr, shapes, texts, clips):
    """V4's checks of the strip, for one drawing (a special frame's layout dump, or one frame of the all-frames
    dump): shapes as the dump lists them (with ord, and probe and top, or for the road's furniture probes), texts
    with key, ord and x, the clipPaths. Returns (clip, order, topmost, gap labels, the number of gap labels): the
    problems of each.
    - DESIGN 2.3: each row's strip clipped to rect 500..1250 x T+20..T+140; what it shows (vehicle, hazard, parked
      and oncoming cars) is under that clip;
    - DESIGN 2.6's drawing order in each row: the road strip and its lines first, then what the strip shows, then
      the labels (tick labels and the gap label after the vehicles);
    - nothing painted over a shape of the strip (its probe point inside the row's clip rect) but what DESIGN draws
      after it: a later shape of the strip in its row, or a label; nor over the road strip and its lines, at each
      of DESIGN 2.8's probe points (furniture_probes, which the dump's points must equal), but what DESIGN draws
      after them (2.6: the furniture first): the strip's lines over the strip, what the strip shows (in the row,
      later), or a label;
    - DESIGN 2.6: the gap label at the middle of the gap mark (the middle of its two end bars)."""
    badc = []
    for sh in shapes:
        g, row = sh.get("g"), sh.get("row")
        if g not in CONTENT or row is None:
            if sh.get("clip") is not None:
                badc.append(("%s row %s clipped" % (g, row), sh.get("clip")))
            continue
        T = ROWT[row]
        m = re.fullmatch(r"url\(\s*[\"']?#([\w-]+)[\"']?\s*\)", sh.get("clip") or "")
        if m is None:
            if g in CLIPPED:
                badc.append(("%s row %d not clipped" % (g, row), sh.get("clip")))
            continue
        c = (clips or {}).get(m.group(1))
        if not c or c.get("units") not in (None, "userSpaceOnUse") or c.get("transform") or c.get("n") != 1 or \
                len(c.get("rects") or []) != 1 or \
                not all(near(a, b, 1e-6) for a, b in zip(c["rects"][0], (500, T + 20, 750, 120))):
            badc.append(("%s row %d clipped by %s" % (g, row, m.group(1)), c, "DESIGN 2.3: rect (500, %d, 750, 120)" % (T + 20)))
    bado = []

    def srt(lst):
        return sorted(lst, key=lambda o: (o is None, o or 0))

    for i, T in enumerate(ROWT):
        furn = [s.get("ord") for s in shapes if s.get("row") == i and s.get("g") in FURNITURE - {"sep"}]
        cont = [s.get("ord") for s in shapes if s.get("row") == i and s.get("g") in CONTENT]
        labs = [t.get("ord") for t in texts if re.fullmatch(r"v%d\.(tick\.\w+|gap)" % i, t["key"])]
        road = [s.get("ord") for s in shapes if s.get("row") == i and s.get("g") == "road"]
        if any(o is None for o in furn + cont + labs) or len(road) != 1 or \
                (furn and min(furn) != road[0]) or (furn and cont and max(furn) > min(cont)) or \
                (cont and labs and max(cont) > min(labs)) or (furn and labs and max(furn) > min(labs)):
            bado.append(("row %d" % i, "road and lines at %s, the strip's shapes %s, labels %s" % (
                srt(furn), srt(cont)[:3] + ["..."] + srt(cont)[-2:] if len(cont) > 5 else srt(cont), srt(labs))))
    badt = []

    def later(top, sh, kinds):
        """top is a shape of one of kinds, in sh's row, after sh in document order"""
        return (top.get("g") in kinds and top.get("row") == sh.get("row") and top.get("ord") is not None and
                sh.get("ord") is not None and top["ord"] > sh["ord"])

    def covered(top, sh, allowed):
        """what is topmost at a probe point of sh is sh itself, a text, or what DESIGN draws after sh (allowed)"""
        return top == "self" or (isinstance(top, dict) and (top.get("tag") == "text" or later(top, sh, allowed)))

    for sh in shapes:
        g, row = sh.get("g"), sh.get("row")
        if row is None or not (g in CONTENT or g in ROADLINE_Y or g == "road"):
            continue
        T = ROWT[row]
        if g in CONTENT:
            p = sh.get("probe")
            if not p or not (500 < p[0] < 1250 and T + 20 < p[1] < T + 140):
                if not p:
                    badt.append(("%s row %s: no probe point in the dump" % (g, row),))
                continue
            if not covered(sh.get("top"), sh, CONTENT):
                badt.append(("%s row %s at (%.1f, %.1f)" % (g, row, p[0], p[1]), "under %r" % (sh.get("top"),)))
            continue
        # the road's furniture: at each of DESIGN 2.8's probe points, worked out here, the page's points must be
        # those, and nothing over any of them but what 2.6 draws after the shape
        want, probes = furniture_probes(g, T), sh.get("probes")
        if not isinstance(probes, list) or len(probes) != len(want) or not all(
                isinstance(q, list) and len(q) == 3 and near(q[0], w[0]) and near(q[1], w[1]) for q, w in zip(probes, want)):
            badt.append(("%s row %s: the probe points %s, DESIGN 2.8: %d points %s" % (
                g, row, "none" if not isinstance(probes, list) else "%d, %s" % (len(probes), [q[:2] for q in probes[:3]]),
                len(want), want[:3]),))
            continue
        allowed = CONTENT | (set(ROADLINE_Y) if g == "road" else set())
        under = [(q[0], q[1], q[2]) for q in probes if not covered(q[2], sh, allowed)]
        if under:
            badt.append(("%s row %s at %d of its %d points, the first (%.1f, %.1f)" % (
                g, row, len(under), len(probes), under[0][0], under[0][1]), "under %r" % (under[0][2],)))
    badg, ngap = [], 0
    for t in texts:
        m = re.fullmatch(r"v([0-3])\.gap", t["key"])
        if not m:
            continue
        ngap += 1
        bars = sorted(float(s["a"]["x1"]) for s in shapes if s.get("g") == "gap" and s.get("row") == int(m.group(1))
                      and s["a"].get("x1") is not None and s["a"].get("x1") == s["a"].get("x2"))
        if len(bars) != 2 or not near(t.get("x"), (bars[0] + bars[1]) / 2):
            badg.append((t["key"], t.get("x"), bars))
    return badc, bado, badt, badg, ngap


CLIP_CHECK = "each row's strip clipped to rect 500..1250 x T+20..T+140 (DESIGN 2.3)"
ORDER_CHECK = "the drawing order of DESIGN 2.6 in each row (road strip, lines, then what it shows, then labels)"
TOP_CHECK = ("nothing painted over a shape of the strip, nor over the road strip and its lines, but what DESIGN draws "
             "after it")


def check_graphics(what, fr, d, sc):
    """V4 for one drawing: the shapes the DOM holds, against the frame; each row's clip and drawing order; nothing
    painted over a shape of the strip or the road's furniture but what DESIGN draws after it; a gap label at the
    middle of its mark (strip_problems)."""
    lay = d["layout"]
    shapes = lay.get("shapes", [])
    bad = graphics_problems(fr, shapes, sc["rec"].get("parked") or [])
    check("%s: V4 the picture follows the frame: the shapes in the DOM where its numbers put them" % what, not bad,
          bad[:6])
    badc, bado, badt, badg, ngap = strip_problems(fr, shapes, lay["texts"], lay.get("clips") or {})
    check("%s: V4 %s" % (what, CLIP_CHECK), not badc, badc[:6])
    check("%s: V4 %s" % (what, ORDER_CHECK), not bado, bado[:4])
    check("%s: V4 %s" % (what, TOP_CHECK), not badt, badt[:6])
    check("%s: V4 each gap label (%d) at the middle of its mark's end bars" % (what, ngap), not badg, badg)


def check_resources(what, d):
    """V6, the page's side: it loaded nothing but this server's /info and /stream."""
    origin = d.get("origin") or ""
    o = urllib.parse.urlsplit(origin)
    bad = []
    if o.scheme != "http" or o.hostname not in ("localhost", "127.0.0.1"):
        bad.append("the page's origin " + origin)
    for r in d.get("resources", []):
        u = urllib.parse.urlsplit(r)
        # /favicon.ico of this same server is the browser's own request, which headless Chrome lists
        # here on some starts and not on others; the page cannot ask for it (check_page_source: no
        # <link>, fetch only /info and /stream), and the server answers it 404. Any other path, and
        # anything from another origin, fails.
        if (u.scheme, u.hostname, u.port) != (o.scheme, o.hostname, o.port) or \
                u.path not in ("/info", "/stream", "/favicon.ico") or (u.path == "/favicon.ico" and u.query):
            bad.append(r)
    check("%s: V6 nothing loaded but this server's /info and /stream (%d)" % (what, len(d.get("resources", []))),
          not bad, bad)


def check_page_source():
    """V6, the page's source: no outside resource named."""
    with open(PAGE, encoding="utf-8") as f:
        src = f.read()
    bad = []
    for m in re.finditer(r"""\b(?:src|href|xlink:href)\s*=\s*["']?\s*([^"'\s>]*)""", src, re.I):
        if re.match(r"(https?:|//)", m.group(1), re.I):
            bad.append(m.group(0))
    for m in re.finditer(r"""url\(\s*["']?\s*([^"')\s]*)""", src, re.I):
        if re.match(r"(https?:|//)", m.group(1), re.I):
            bad.append(m.group(0))
    low = src.lower()
    for pat in ("<link", "<img", "<iframe", "<object", "<embed", "<audio", "<video", "<source", "@import",
                "@font-face", "websocket", "eventsource", "xmlhttprequest", "sendbeacon", "importscripts"):
        if pat in low:
            bad.append(pat)
    for m in re.finditer(r"<script\b[^>]*\bsrc\s*=", src, re.I):
        bad.append(m.group(0))
    for m in re.finditer(r"\bfetch\s*\(\s*([^,)]*)", src):
        if not re.match(r"""["'`]/(info|stream)\b""", m.group(1).strip()):
            bad.append(m.group(0))
    for m in re.finditer(r"\bimport\s*\(", src):
        bad.append(m.group(0))
    # anywhere in the file (a string, a template, a comment, a URL put together at run time): no scheme that
    # reaches out, but the SVG namespace's name; no protocol-relative string; no element or call that loads
    for m in re.finditer(r"(?i)\b(?:https?|wss?|ftp)\s*:", src):
        if not src.startswith("http://www.w3.org/2000/svg", m.start()):
            bad.append(src[m.start():m.start() + 40])
    for m in re.finditer(r"""["'`]\s*//[^"'`\s]""", src):
        bad.append(m.group(0))
    for pat in (r"\bnew\s+Image\b", r"\bnew\s+(?:Shared)?Worker\b", r"\.src\s*=",
                r"""setAttribute(?:NS)?\s*\([^)]*["'](?:src|href|xlink:href)["']""", r"\bnavigator\s*\.",
                r"\bwindow\.open\b", r"\blocation\s*\.\s*(?:href|assign|replace)\b", r"<a\s[^>]*\bhref\b",
                r"\bnew\s+Request\b", r"\bcreateElement\s*\("):
        for m in re.finditer(pat, src):
            bad.append(m.group(0))
    check("index.html: V6 names no outside resource (no link, img, script src, @import, @font-face, no "
          "http:, https: or // anywhere but the SVG namespace, no Image, Worker, .src or src/href attribute set "
          "at run time; fetch only /info and /stream)", not bad, bad)


def by_frame(sc, at):
    if at == "end":
        return end_frame(sc)
    return frame_numbered(sc, int(at))


def check_frame(what, sc, fr, d, speed):
    """Every check of one frame drawn still (a special frame, the end frame, the STOPPED case): its number, V1, V2,
    V8, V9 (check_texts), V3, V4 (check_graphics), V5 (check_layout), V6 (check_resources)."""
    rec = sc["rec"]
    check(what + ": frame number %s" % fr["n"], d.get("frame_n") == fr["n"], d.get("frame_n"))
    exp = expected_sheet(sc, fr, speed or 1)
    check_texts(what, exp, d, sc, fr, False)
    shown = dom_texts(d)
    if fr.get("why") == "end":
        check("%s: V3 no speed label on the end frame (in the DOM)" % what, "top.speed" not in shown,
              shown.get("top.speed"))
    else:
        eff = speed_in_effect(rec["labels"], fr, speed or 1)
        want = rec["labels"].get("speed.%d" % eff, [None])[0]
        check("%s: V3 speed label %r in the DOM (chosen %s, slow %s)" % (what, want, speed or 1, fr.get("slow")),
              shown.get("top.speed") == want and want is not None, shown.get("top.speed"))
    check_graphics(what, fr, d, sc)
    check_layout(what, d, False)
    check_resources(what, d)


def check_scene(stream, sc):
    rec = sc["rec"]
    n = rec["scene"]
    print("== scene %s of %s, seed %s: %s ==" % (n, rec.get("of"), rec.get("seed"), rec.get("title")))
    if not sc["frames"]:
        check("scene %s has frames" % n, False, "none")
        return
    if end_frame(sc) is None:
        check("scene %s has an end frame" % n, False, "none")
        return
    special = special_frames(sc)
    ats = [str(k) for k in sorted(special)] + ["end"]
    results = {}
    for speed in (None,) + SPEEDS[1:]:
        lst = ats + (["panel"] if speed is None else [])
        got, err = dump(stream, n, ",".join(lst), speed)
        tag = "default speed" if speed is None else "speed=%d" % speed
        if got is None:
            check("scene %s: the page drew frames %s at %s" % (n, ",".join(lst), tag), False, err)
            continue
        if not isinstance(got, list) or len(got) != len(lst):
            check("scene %s: the page drew %d drawings at %s" % (n, len(lst), tag), False,
                  "%s entries" % (len(got) if isinstance(got, list) else type(got).__name__))
            continue
        for at, d in zip(lst, got):
            if at == "panel":
                what = "scene %s panel" % n
            else:
                fr = by_frame(sc, at)
                why = "end frame" if at == "end" else ", ".join(special.get(int(at), []))
                what = "scene %s frame %s (%s), %s" % (n, fr["n"] if fr else at, why, tag)
            if d.get("error"):
                check(what + ": drawn", False, d.get("error"))
                continue
            ok_scene = d.get("scene") == n
            check(what + ": the page drew scene %s" % n, ok_scene, d.get("scene"))
            if at == "panel":
                exp = expected_panel(sc, stream)
                check_texts(what, exp, d, sc, None, True)
                check_layout(what, d, True)
                pf = dom_texts(d).get("p.file")
                check("%s: V7 p.file, as the DOM shows it, is \"replay of %s\"" % (what, os.path.basename(stream)),
                      pf == "replay of " + os.path.basename(stream), pf)
                check_resources(what, d)
                continue
            check_frame(what, sc, fr, d, speed)
            if speed is None and at == "end":
                results["end"] = d
    # V13: every frame of the scene, drawn and read back from the DOM: its texts and its picture
    got, err = dump(stream, n, "all")
    if isinstance(got, list):
        got = got[0] if len(got) == 1 else None
    if got is None or not isinstance(got, dict):
        check("scene %s: V13 the page drew every frame" % n, False, err or "no dump")
    else:
        frs = got.get("frames") or []
        check("scene %s: V13 the page drew every frame of the stream (%d), in order" % (n, len(sc["frames"])),
              [f.get("n") for f in frs] == [f["n"] for f in sc["frames"]], "%d drawn" % len(frs))
        badt, badg = [], []
        # V4's strip checks on every frame (strip_problems): the clip, the drawing order, what is topmost (the
        # strip's shapes and the road's furniture), the gap labels; and the dump's own record of each text's place
        # covering every text the frame shows (else a gap or tick label could escape the order and place checks)
        bads = {"clip": [], "order": [], "top": [], "gap": [], "tpos": []}
        ngaps = 0
        for fr, gf in zip(sc["frames"], frs):
            exp = {k: v[0] for k, v in expected_sheet(sc, fr, 1).items()}
            shown = gf.get("texts") or {}
            if shown != exp:
                diff = sorted(k for k in set(exp) | set(shown) if exp.get(k) != shown.get(k))
                badt.append("frame %s: %s" % (fr["n"], "; ".join("%s shows %r, the stream %r" % (
                    k, shown.get(k), exp.get(k)) for k in diff[:3])))
            g = graphics_problems(fr, gf.get("shapes") or [], sc["rec"].get("parked") or [])
            if g:
                badg.append("frame %s: %s" % (fr["n"], g[:2]))
            tpos = gf.get("tpos")
            if not isinstance(tpos, list) or sorted(t.get("key") for t in tpos if isinstance(t, dict)) != sorted(shown):
                bads["tpos"].append("frame %s: %s" % (fr["n"], "no tpos" if not isinstance(tpos, list) else
                                                      sorted(set(t.get("key") for t in tpos if isinstance(t, dict)) ^
                                                             set(shown))[:4]))
                tpos = [t for t in tpos or [] if isinstance(t, dict)]
            c, o, t_, gl, ng = strip_problems(fr, gf.get("shapes") or [], tpos, gf.get("clips"))
            ngaps += ng
            for name, lst, k in (("clip", c, 2), ("order", o, 2), ("top", t_, 2), ("gap", gl, 2)):
                if lst:
                    bads[name].append("frame %s: %s" % (fr["n"], lst[:k]))
        check("scene %s: V13 in every frame (%d), each text the DOM shows as the stream gives it, and no other"
              % (n, len(frs)), not badt and frs, "%d frames wrong: %s" % (len(badt), badt[:3]))
        check("scene %s: V13 in every frame (%d), the picture follows the frame (V4's shapes)" % (n, len(frs)),
              not badg and frs, "%d frames wrong: %s" % (len(badg), badg[:3]))
        check("scene %s: V13 in every frame (%d), each text the DOM shows with its key, place in document order and x "
              "in the dump" % (n, len(frs)), not bads["tpos"] and frs,
              "%d frames wrong: %s" % (len(bads["tpos"]), bads["tpos"][:3]))
        for name, what in (("clip", "V4 " + CLIP_CHECK), ("order", "V4 " + ORDER_CHECK), ("top", "V4 " + TOP_CHECK),
                           ("gap", "V4 each gap label (%d in all) at the middle of its mark's end bars" % ngaps)):
            check("scene %s: V13 in every frame (%d), %s" % (n, len(frs), what), not bads[name] and frs,
                  "%d frames wrong: %s" % (len(bads[name]), bads[name][:3]))
        check_resources("scene %s, every frame" % n, got)
    # V10: the end frame alone, through the single-frame path
    if "end" in results:
        one, err = dump(stream, n, "end")
        if one is None:
            check("scene %s: the page drew the end frame alone" % n, False, err)
        else:
            if isinstance(one, list):
                one = one[0] if len(one) == 1 else {}
            a, b = results["end"], one
            # the DOM only: each text's key, the text it shows and its box (the page's "drawn" record is not read)
            ta = [(t["key"], t["s"], t["box"]) for t in a["layout"]["texts"]]
            tb = [(t["key"], t["s"], t["box"]) for t in (b.get("layout") or {}).get("texts", [])]
            check("scene %s: V10 the end frame drawn alone (at=end) shows what the batch drew (the DOM's texts and "
                  "boxes)" % n, ta == tb, sorted(set(map(repr, ta)) ^ set(map(repr, tb)))[:6])


# ---- V14: STOPPED's gap mark, on a frame of the stream made STOPPED -------------------------------------
#
# No recorded scene shows a gap mark: it is drawn only for STOPPED (DESIGN 2.6, 3.5), and no vehicle of the five
# scenes stands still (DESIGN 4.4: the lowest speed of the 20 runs is 4.42 m/s). So the gap mark and the gap label's
# place are drawn here on a copy of the stream under test in which one real recorded frame, and nothing else, is
# given STOPPED's fields by DESIGN 3.5's and 2.6's rules, the distance being 3.5's measure on that frame's own numbers;
# the copy is checked against the stream (V14a), so that the page's input in this case cannot drift from its real
# input, then drawn and checked as a special frame is (V14b). The frame is a running one (a real STOPPED frame comes
# once the vehicle stands, at its run's end): what is tested is the mark and its label where a stop at that place
# would put them, with the frame's other texts, ticks and shapes as recorded.

SCENARIOS = os.path.join(ROOT, "tests", "data", "scenarios-equiv.txt")
FS_CONST = os.path.join(ROOT, "src", "common", "fs_const.h")


def vehicle_box():
    """(FS_FRONT, FS_REAR, FS_HALF_W) in metres, read from src/common/fs_const.h: the vehicle's box about its
    reference point, which world.c's check() measures from."""
    with open(FS_CONST, encoding="utf-8") as f:
        src = f.read()
    got = []
    for name in ("FS_FRONT", "FS_REAR", "FS_HALF_W"):
        m = re.search(r"\b%s\s*=\s*(0x[0-9a-fA-F.p+-]+)\s*;" % name, src)
        if not m:
            raise CannotRun("%s not found in %s" % (name, FS_CONST))
        got.append(float.fromhex(m.group(1)))
    return tuple(got)


def hazard_radius(seed):
    """The radius (m) of the first object of the scenario with this seed in tests/data/scenarios-equiv.txt (its obj
    line: id x y r ...), or None."""
    cur = None
    with open(SCENARIOS, encoding="utf-8") as f:
        for line in f:
            tok = line.split()
            if not tok or line.startswith("#"):
                continue
            if tok[0] == "scenario":
                cur = len(tok) > 2 and tok[2] == str(seed)
            elif cur and tok[0] == "obj":
                return float.fromhex(tok[4])
    return None


def edge_gap(v, hz, r, box):
    """DESIGN 3.5's distance (m) for STOPPED, on a frame's own numbers: from the vehicle's box to the hazard's circle,
    as world.c's check() and scene_main.c's edge_gap() measure it, the reference point taken back from the front
    (f, yf, psi: front = s + FS_FRONT cos psi, yf = ey + FS_FRONT sin psi) and the hazard at (x, y) of radius r."""
    front, rear, half = box
    psi = v["psi"] / 1000
    c, sn = math.cos(psi), math.sin(psi)
    s, ey = v["f"] / 1000 - front * c, v["yf"] / 1000 - front * sn
    dx, dy = hz[1] / 1000 - s, hz[2] / 1000 - ey
    bx, by = dx * c + dy * sn, -dx * sn + dy * c
    return math.hypot(max(-rear - bx, bx - front, 0.0), max(-half - by, by - half, 0.0)) - r


def stopped_row(v, r, box):
    """(d, gap) for a vehicle of a frame that STOPPED could be given, or None: its hazard drawn and not hit (state 1
    or 2), 3.5's distance d at least 0.1 m, the gap mark's far end (the front plus d, to the mm below: 2.6) not past
    the hazard's near edge along the road."""
    hz = (v.get("hz") or [[None, 0, 0, 0]])[0]
    if hz[3] not in (1, 2) or not all(isinstance(v.get(k), int) for k in ("f", "yf", "psi")):
        return None
    d = edge_gap(v, hz, r, box)
    gap = v["f"] + math.floor(1000 * d)
    if d < 0.1 or gap > hz[1] - 1000 * r:
        return None
    return d, gap


def stopped_choice(scenes, box):
    """(scene index, frame, {row: (d, gap)}) for the STOPPED case, or None. The first scene whose hazard is an object
    (the class in which foresight stopped short of its hazard in the reference's runs, DESIGN 4.1), else the first
    scene with a hazard of known radius; of its running frames, the one where 3.5's distance in a row that can be
    given STOPPED (stopped_row) is the smallest (the first such frame): the shortest mark, its label right by the
    car and the hazard. Every row of that frame that can be given STOPPED is."""
    order = sorted(range(len(scenes)), key=lambda j: scenes[j]["rec"].get("hazard") != "object")
    for j in order:
        sc = scenes[j]
        r = hazard_radius(sc["rec"].get("seed"))
        if r is None:
            continue
        best = None
        for fr in sc["frames"]:
            if fr.get("why") == "end":
                continue
            rows = {}
            for i, v in enumerate(fr.get("veh") or []):
                got = stopped_row(v, r, box)
                if got is not None:
                    rows[i] = got
            if rows and (best is None or min(d for d, _ in rows.values()) < min(d for d, _ in best[1].values())):
                best = (fr, rows)
        if best is not None:
            return j, best[0], best[1]
    return None


def make_stopped(fr, rows):
    """The frame fr given STOPPED's fields in each of rows ({row: (d, gap)}) by DESIGN 3.5 and 2.6: v<i>.word STOPPED
    (green), v<i>.detail "%.1f m short" of d (ink), v<i>.gap "%.1f m" of d (green), veh[i].gap the front plus d.
    Nothing else changes."""
    new = json.loads(json.dumps(fr))
    for i, (d, gap) in rows.items():
        new["texts"]["v%d.word" % i] = ["STOPPED", "green"]
        new["texts"]["v%d.detail" % i] = ["%.1f m short" % d, "ink"]
        new["texts"]["v%d.gap" % i] = ["%.1f m" % d, "green"]
        new["veh"][i]["gap"] = gap
    return new


def stream_lines(path):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rb") as f:
        return f.read().decode("utf-8").split("\n")


def stopped_problems(real_path, synth_path, scene, n, r, box):
    """V14a: the copy (as it is on disk, what the page is served) is the stream under test (as it is on disk) line
    for line, but for one line: the frame numbered n of scene `scene`, a frame the stream has, with no gap mark or
    gap label; and that line is that frame with exactly STOPPED's fields changed, in each row the copy gives STOPPED,
    as DESIGN 3.5 and 2.6 give them, worked out again here from the stream's line itself: 3.5's distance d from that
    vehicle's box to its hazard's circle of radius r (at least 0.1 m), the word, "%.1f m short" and "%.1f m" of d, and
    the gap the front plus d (to the mm below), not past the hazard's near edge (its x less r)."""
    bad = []
    a, b = stream_lines(real_path), stream_lines(synth_path)
    if len(a) != len(b):
        return ["%d lines, the stream %d" % (len(b), len(a))]
    diff = [k for k in range(len(a)) if a[k] != b[k]]
    if len(diff) != 1:
        return ["%d lines differ from the stream's: %s" % (len(diff), diff[:5])]
    k = diff[0]
    try:
        ra, rb = json.loads(a[k]), json.loads(b[k])
    except ValueError as e:
        return ["line %d is not JSON: %s" % (k + 1, e)]
    sc_no = None
    for line in a[:k]:
        if line.startswith("{"):
            rec = json.loads(line)
            if rec.get("t") == "scene":
                sc_no = rec.get("scene")
    if ra.get("t") != "frame" or sc_no != scene or ra.get("n") != n or rb.get("n") != n or \
            rb.get("tick") != ra.get("tick"):
        bad.append("line %d: the stream's %s %s of scene %s at tick %s, the copy's %s at tick %s; the case is frame %s "
                   "of scene %s" % (k + 1, ra.get("t"), ra.get("n"), sc_no, ra.get("tick"), rb.get("n"), rb.get("tick"),
                                    n, scene))
    if any("gap" in v for v in ra.get("veh") or []) or any(re.fullmatch(r"v\d\.gap", t) for t in ra.get("texts") or {}):
        bad.append("the stream's frame %s already has a gap mark or label" % n)
    # what changed, field by field: only v<i>.word, v<i>.detail, v<i>.gap and veh[i].gap of the rows given STOPPED,
    # each as 3.5 and 2.6 give it from the stream's own numbers
    want = json.loads(a[k])
    rows = [i for i in range(len(want.get("veh") or []))
            if ((rb.get("texts") or {}).get("v%d.word" % i) or [None])[0] == "STOPPED"]
    if not rows:
        bad.append("no row of the copy's frame is STOPPED")
    for i in rows:
        v, hz = want["veh"][i], (want["veh"][i].get("hz") or [[None, 0, 0, 0]])[0]
        if ((want.get("texts") or {}).get("v%d.word" % i) or [None])[0] == "STOPPED":
            bad.append("row %d: the stream's frame is STOPPED there already" % i)
            continue
        if hz[3] not in (1, 2) or r is None:
            bad.append("row %d: its hazard %r (radius %r) is not drawn, or hit, there" % (i, hz, r))
            continue
        d = edge_gap(v, hz, r, box)
        gap = v["f"] + math.floor(1000 * d)
        if d < 0.1 or gap > hz[1] - 1000 * r:
            bad.append("row %d: 3.5's distance %.4f m from the front %r: under 0.1 m, or the mark's end %r past the "
                       "hazard's near edge %.1f" % (i, d, v["f"], gap, hz[1] - 1000 * r))
            continue
        want["texts"]["v%d.word" % i] = ["STOPPED", "green"]
        want["texts"]["v%d.detail" % i] = ["%.1f m short" % d, "ink"]
        want["texts"]["v%d.gap" % i] = ["%.1f m" % d, "green"]
        want["veh"][i]["gap"] = gap
        vb = rb.get("veh") or []
        got = (vb[i].get("gap") if i < len(vb) and isinstance(vb[i], dict) else None,
               (rb.get("texts") or {}).get("v%d.gap" % i))
        if got != (gap, want["texts"]["v%d.gap" % i]):
            bad.append("row %d: gap %r, label %r; 3.5's distance %.4f m from the front %r: gap %r, label %r (the "
                       "hazard's near edge %.1f)" % (i, got[0], got[1], d, v["f"], gap, want["texts"]["v%d.gap" % i],
                                                     hz[1] - 1000 * r))
    if rb != want:
        keys = sorted(set(rb) | set(want))
        bad.append("the frame differs from the stream's in more than the STOPPED fields: %s" % (
            [k_ for k_ in keys if rb.get(k_) != want.get(k_)],))
    return bad


def check_stopped(stream, scenes):
    """V14 (see above)."""
    print("== STOPPED's gap mark (V14), on a frame of the stream given STOPPED's fields ==")
    gaps = [(sc["rec"]["scene"], fr["n"]) for sc in scenes for fr in sc["frames"]
            if any("gap" in v for v in fr.get("veh") or []) or
            any(re.fullmatch(r"v\d\.gap", t) for t in fr.get("texts", {}))]
    print("  (frames of the stream with a gap mark or label: %d%s)" % (len(gaps), ", %s" % gaps[:5] if gaps else ""))
    box = vehicle_box()
    choice = stopped_choice(scenes, box)
    check("V14 a running frame of the stream with a hazard at least 0.1 m ahead of a vehicle's box, to be given "
          "STOPPED", choice is not None, "none")
    if choice is None:
        return
    j, fr, rows = choice
    sc = scenes[j]
    n = sc["rec"]["scene"]
    r = hazard_radius(sc["rec"].get("seed"))
    new = make_stopped(fr, rows)
    out_dir = os.path.join(ROOT, "build", "viewer-test")
    os.makedirs(out_dir, exist_ok=True)
    base = os.path.basename(stream)
    synth = os.path.join(out_dir, re.sub(r"\.jsonl(\.gz)?$", "", base) + "-stopped.jsonl")
    lines = stream_lines(stream)
    hits = []
    cur = None
    for k, line in enumerate(lines):
        if not line.startswith("{"):
            continue
        rec = json.loads(line)
        if rec.get("t") == "scene":
            cur = rec.get("scene")
        elif rec.get("t") == "frame" and cur == n and rec.get("n") == fr["n"]:
            hits.append(k)
    if len(hits) != 1:
        check("V14 scene %s frame %s found once in the stream's lines" % (n, fr["n"]), False, hits)
        return
    lines[hits[0]] = json.dumps(new, ensure_ascii=False, separators=(",", ":"))
    with open(synth, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    what = "V14 scene %s frame %s given STOPPED in rows %s (%s)" % (
        n, fr["n"], ", ".join(str(i) for i in sorted(rows)), ", ".join("%.3f m" % rows[i][0] for i in sorted(rows)))
    bad = stopped_problems(stream, synth, n, fr["n"], r, box)
    check("%s: V14a the case is the stream under test but for that real frame, in which only STOPPED's fields "
          "changed, as DESIGN 3.5 and 2.6 give them from the frame's own numbers (the hazard's radius %s m), the mark "
          "ending at or before the hazard's near edge" % (what, "%.4f" % r), not bad, bad)
    got, err = dump(synth, n, str(fr["n"]))
    if isinstance(got, list):
        got = got[0] if len(got) == 1 else None
    if not isinstance(got, dict) or got.get("error"):
        check("%s: V14b drawn" % what, False, err or (got or {}).get("error"))
        return
    check(what + ": V14b the page drew scene %s" % n, got.get("scene") == n, got.get("scene"))
    synth_sc = {"rec": sc["rec"], "frames": [new if f is fr else f for f in sc["frames"]], "events": sc["events"]}
    check_frame(what + ": V14b", synth_sc, new, got, None)
    lay = got.get("layout") or {}
    drawn = {i: (sum(1 for s in lay.get("shapes", []) if s.get("g") == "gap" and s.get("row") == i),
                 "v%d.gap" % i in dom_texts(got)) for i in rows}
    check("%s: V14b a gap mark (3 lines) and its label in each STOPPED row" % what,
          all(v == (3, True) for v in drawn.values()), drawn)


FRAME_MS = 16     # the animation frame the pacing check plays at (the page's play= hook)


def play_model(scenes, first, speed, until):
    """DESIGN 2.10's playback, at animation frames of FRAME_MS: a simulated clock in ticks advances by the
    wall time times the speed in effect; the last frame whose tick it has reached is shown; the end frame
    is held 4 s, the panel 30 s, then the next scene. Yields (now, scene index, frame index, phase)."""
    si, fi, phase = first, 0, "play"
    sim, last, t0 = scenes[si]["frames"][0]["tick"], None, 0
    for now in range(0, until + 1, FRAME_MS):
        if last is None:
            last = now
        dt = now - last
        last = now
        frames = scenes[si]["frames"]
        if phase == "play":
            sim += dt / speed_in_effect(scenes[si]["rec"]["labels"], frames[fi], speed)
            while fi + 1 < len(frames) and frames[fi + 1]["tick"] <= sim:
                fi += 1
            if frames[fi].get("why") == "end":
                phase, t0 = "hold", now
        elif phase == "hold":
            if now - t0 >= 4000:
                phase, t0 = "panel", now
        elif phase == "panel":
            if now - t0 >= 30000 and si + 1 < len(scenes):
                si, fi, phase = si + 1, 0, "play"
                sim = scenes[si]["frames"][0]["tick"]
        yield now, si, fi, phase


def check_pacing(stream, scenes, k):
    """V11 for the scene scenes[k], played from its start."""
    n = scenes[k]["rec"]["scene"]
    for speed in (None, 4):
        sp = speed or 1
        trans, prev, t_panel = [], None, None
        for now, si, fi, phase in play_model(scenes, k, sp, 3600 * 1000):
            if (si, fi, phase) != prev:
                trans.append((now, si, fi, phase))
                prev = (si, fi, phase)
            if phase == "panel" and t_panel is None:
                t_panel = now
            if si != k and now - trans[-1][0] >= 1000:
                break
            if si == k and t_panel is not None and now - t_panel >= 13000:
                break
        end = now
        firsts = {}
        for now, si, fi, phase in trans:
            fr = scenes[si]["frames"][fi]
            if si == k and phase == "play" and fr.get("slow") == 1:
                firsts.setdefault("the first slow frame", now)
            if si == k and phase == "hold":
                firsts.setdefault("the end frame", now)
            if si == k and phase == "panel":
                firsts.setdefault("the panel", now)
            if si != k:
                firsts.setdefault("the next scene", now)
        pts = {1000: "1 s", end: "the last point played"}
        for what, t in firsts.items():
            pts.setdefault(t, what)
            if t >= FRAME_MS:
                pts.setdefault(t - FRAME_MS, "just before " + what)
        times = sorted(pts)
        got, err = dump_play(stream, n, times, speed)
        tag = "default speed" if speed is None else "speed=%d" % speed
        if got is None:
            check("scene %s: the page played at %s" % (n, tag), False, err)
            continue
        if not isinstance(got, list) or len(got) != len(times):
            check("scene %s: the page played %d times at %s" % (n, len(times), tag), False, short(got, 200))
            continue
        for t, d in zip(times, got):
            now, si, fi, phase = [x for x in trans if x[0] <= t][-1]
            sc = scenes[si]
            fr = sc["frames"][fi]
            panel = phase == "panel"
            want = (sc["rec"]["scene"], None if panel else fr["n"], panel)
            have = (d.get("scene"), d.get("frame_n"), d.get("panel"))
            if panel or fr.get("why") == "end":
                wsp = None
            else:
                wsp = sc["rec"]["labels"].get("speed.%d" % speed_in_effect(sc["rec"]["labels"], fr, sp), [None])[0]
            shown = dom_texts(d) if d.get("layout") else {}
            hsp = shown.get("top.speed")
            check("scene %s played %d ms at %s (%s): %s, speed label %r" % (
                n, t, tag, pts[t], "scene %s panel" % want[0] if panel else "scene %s frame %s" % want[:2], wsp),
                have == want and hsp == wsp, "scene %s frame %s panel %s, speed label %r" % (have + (hsp,)))
            exp = expected_panel(sc, stream) if panel else expected_sheet(sc, fr, sp)
            wt = {k: v[0] for k, v in exp.items()}
            diff = sorted(k for k in set(wt) | set(shown) if wt.get(k) != shown.get(k))
            check("scene %s played %d ms at %s: V11 the texts in the DOM are that %s's" % (
                n, t, tag, "panel" if panel else "frame"), not diff,
                ["%s shows %r, the stream %r" % (k, shown.get(k), wt.get(k)) for k in diff[:4]])


def model_sim(sc, sim, ms, chosen):
    """DESIGN 2.10's playback clock in steps of 1 ms: from sim, for ms of wall time, at the speed in effect
    (the chosen one, or 1/20 while the frame reached is slow)."""
    frames, lab = sc["frames"], sc["rec"]["labels"]
    ticks = [f["tick"] for f in frames]
    for _ in range(max(0, int(round(ms)))):
        fr = frames[max(0, bisect.bisect_right(ticks, sim) - 1)]
        sim += 1.0 / speed_in_effect(lab, fr, chosen)
    return sim


LIVE_READS = ["A speed 1", "B speed 1", "C speed 1/4", "D speed 1/4", "E speed 1/20", "F speed 1/20",
              "G0 after Home", "G slow window", "H slow window", "I paused", "J still paused", "K right", "L left", "M panel",
              "N back from the panel", "O next scene", "P scene before", "Q playing again"]


def check_live(stream, scenes):
    """V12: the page as a viewer runs it (viewer/headless.py live): no at, no dump, no play hook, its own
    requestAnimationFrame loop in real time, driven by keys (DESIGN 2.10). The readings are judged here: at
    each, the frame shown is the one its playback clock has reached and the DOM shows that frame's texts (or
    the panel's); between two readings the clock ran at the speed in effect (DESIGN 2.10's rule, worked out
    here from the stream, within 12% and 60 ms of wall time); S, Space, Right, Left, H, PageDown, PageUp and
    Home do what DESIGN 2.10 says; and nothing was loaded but this server's /info and /stream."""
    print("== live (real time, keys) ==")
    first = scenes[0]
    args = [sys.executable, "-B", HEADLESS, "live", stream, str(first["rec"]["scene"])]
    r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode == 2:
        raise CannotRun(r.stderr.strip() or "headless.py ended with status 2")
    try:
        got = json.loads(r.stdout) if r.returncode == 0 else None
    except ValueError:
        got = None
    if not isinstance(got, list):
        check("V12 live: the page played in real time", False, r.stderr.strip() or short(r.stdout, 200))
        return
    R = {x["label"]: x for x in got if isinstance(x, dict) and "now" in x}
    missing = [l for l in LIVE_READS if l not in R]
    check("V12 live: every reading taken (%d)" % len(LIVE_READS), not missing, missing)
    if missing:
        return
    lab = first["rec"]["labels"]
    offered = [d for d in SPEEDS if "speed.%d" % d in lab]
    nxt = lambda c: offered[(offered.index(c) + 1) % len(offered)] if c in offered else c

    def frame_of(x):
        if not (isinstance(x.get("si"), int) and 0 <= x["si"] < len(scenes)):
            return None, None
        sc = scenes[x["si"]]
        fi = x.get("fi")
        return sc, (sc["frames"][fi] if isinstance(fi, int) and 0 <= fi < len(sc["frames"]) else None)

    # the session in order: the speed chosen at each reading (S cycles through the offered speeds; worked out here
    # from the keys pressed, not read from the page), and each Home press with the page's clock right after it
    seq = [x for x in got if isinstance(x, dict) and "label" in x]
    model_chosen, homes, c = {}, [], 1
    for j, x in enumerate(seq):
        if x["label"] == "key s":
            c = nxt(c)
        elif x["label"] == "key home":
            after = next((y for y in seq[j + 1:] if y["label"] in LIVE_READS), None)
            homes.append((x, after, c))
        elif x["label"] in LIVE_READS:
            model_chosen[x["label"]] = c

    def shows(label, panel=False):
        """the reading shows its frame (or the panel), with the stream's texts in the DOM"""
        x = R[label]
        sc, fr = frame_of(x)
        if sc is None or fr is None:
            return False, "scene index %r frame index %r" % (x.get("si"), x.get("fi"))
        exp = expected_panel(sc, stream) if panel else expected_sheet(sc, fr, model_chosen.get(label, 1))
        wt = {k: v[0] for k, v in exp.items()}
        diff = sorted(k for k in set(wt) | set(x.get("texts", {})) if wt.get(k) != x["texts"].get(k))
        clock = True
        if not panel and x.get("playing") and x.get("phase") == "play":
            k = sc["frames"].index(fr)
            clock = fr["tick"] <= x["sim"] + 1e-9 and (k + 1 == len(sc["frames"]) or x["sim"] < sc["frames"][k + 1]["tick"])
        return (not diff and clock and bool(x.get("panelKey")) == panel), \
            "scene %s frame %s sim %s panel %s: %s" % (sc["rec"]["scene"], fr["n"], x.get("sim"), x.get("panelKey"),
                                                     ["%s shows %r, the stream %r" % (k, x["texts"].get(k), wt.get(k))
                                                      for k in diff[:3]] if diff else "the clock is past its frame")

    for label in ("A speed 1", "B speed 1", "C speed 1/4", "D speed 1/4", "E speed 1/20", "F speed 1/20",
                  "G0 after Home", "G slow window", "H slow window", "I paused", "K right", "L left", "N back from the panel",
                  "O next scene", "P scene before"):
        ok, why = shows(label)
        check("V12 live, %s: the frame its playback clock has reached, with the stream's texts in the DOM" % label,
              ok, why)
    # the clock between two readings, at the speed in effect
    c = 1
    for a, b, presses in (("A speed 1", "B speed 1", 0), ("C speed 1/4", "D speed 1/4", 1),
                          ("E speed 1/20", "F speed 1/20", 1), ("G slow window", "H slow window", 1)):
        for _ in range(presses):
            c = nxt(c)
        xa, xb = R[a], R[b]
        want = model_sim(first, xa["sim"], xb["now"] - xa["now"], c) if xa.get("si") == 0 else None
        adv = (want - xa["sim"]) if want is not None else 0
        ok = want is not None and xa.get("chosen") == c == xb.get("chosen") and xa.get("playing") and \
            xb.get("playing") and xa.get("phase") == xb.get("phase") == "play" and xb.get("si") == 0 and \
            abs(xb["sim"] - want) <= 0.12 * abs(adv) + 60.0 * adv / max(1.0, xb["now"] - xa["now"]) + 2
        check("V12 live, %s to %s: the clock ran at the speed in effect (chosen 1/%d, 1/20 while slow)" % (a, b, c),
              ok, "chosen %r, %r; ticks %.1f to %.1f in %.0f ms; DESIGN 2.10 gives %s" % (
                  xa.get("chosen"), xb.get("chosen"), xa["sim"], xb["sim"], xb["now"] - xa["now"],
                  "%.1f" % want if want is not None else "?"))
    # Home: the first scene from its first frame, playing, its clock from the first frame's tick at the speed in
    # effect since the press (DESIGN 2.10; the tolerance of the pairs above)
    t0 = first["frames"][0]["tick"]
    check("V12 live: Home pressed %d times, each followed by a reading" % len(homes),
          len(homes) == 4 and all(a is not None for _, a, _ in homes), [(k.get("t"), a and a["label"]) for k, a, _ in homes])
    for k, a, c in homes:
        if a is None:
            continue
        ms = (a["now"] - k["t"]) if isinstance(k.get("t"), (int, float)) and isinstance(a.get("now"), (int, float)) else None
        want = model_sim(first, t0, ms, c) if ms is not None and ms >= 0 else None
        adv = (want - t0) if want is not None else 0
        ok = want is not None and a.get("si") == 0 and a.get("playing") is True and a.get("phase") == "play" and \
            not a.get("panelKey") and abs(a["sim"] - want) <= 0.12 * abs(adv) + 60.0 * adv / max(1.0, ms) + 2
        check("V12 live, Home then %s: the first scene from its first frame (tick %s), its clock at the speed in "
              "effect since the press (chosen 1/%d)" % (a["label"], t0, c), ok,
              "scene index %r, playing %r, phase %r; tick %r %s ms after the press; DESIGN 2.10 gives %s" % (
                  a.get("si"), a.get("playing"), a.get("phase"), a.get("sim"),
                  "%.0f" % ms if ms is not None else "? (no time recorded for the key)",
                  "%.1f" % want if want is not None else "?"))
    # A to F and G0: where the session places them, at the chosen speed (no slow frame reached, unless 1/20 is
    # chosen)
    off = []
    for label in LIVE_READS[:7]:
        sc_, fr_ = frame_of(R[label])
        cc = model_chosen.get(label)
        if fr_ is None or R[label].get("si") != 0 or speed_in_effect(lab, fr_, cc) != cc:
            off.append("%s: scene index %r, frame %r, slow %r, chosen 1/%s" % (
                label, R[label].get("si"), fr_ and fr_["n"], fr_ and fr_.get("slow"), cc))
    check("V12 live: readings A to F and G0 in the first scene at the chosen speed (1, 1/4, 1/20, 1; no slow frame "
          "reached)", not off, off)
    # G and H: in the slow window, where the page drops to 1/20 by itself
    first_slow = next((f["tick"] for f in first["frames"] if f.get("slow") == 1), None)
    badg = []
    for label in ("G slow window", "H slow window"):
        _, fg = frame_of(R[label])
        if first_slow is None or fg is None or fg.get("slow") != 1 or \
                R[label]["texts"].get("top.speed") != lab.get("speed.20", [None])[0]:
            badg.append("%s: frame %r, slow %r, tick %r (first slow tick %r), speed label %r" % (
                label, fg and fg["n"], fg and fg.get("slow"), R[label].get("sim"), first_slow,
                R[label]["texts"].get("top.speed")))
    check("V12 live: G and H in the slow window, where the page dropped to 1/20 by itself (speed label %r)" %
          lab.get("speed.20", [None])[0], not badg, badg)
    i_, j_, k_, l_ = R["I paused"], R["J still paused"], R["K right"], R["L left"]
    check("V12 live: Space pauses (the clock and the frame stand still)",
          i_.get("playing") is False and j_.get("playing") is False and i_["sim"] == j_["sim"] and
          i_.get("fi") == j_.get("fi") and i_.get("texts") == j_.get("texts"),
          "playing %r %r, ticks %r %r" % (i_.get("playing"), j_.get("playing"), i_["sim"], j_["sim"]))
    check("V12 live: Right shows the next frame, Left the one before, both paused",
          k_.get("fi") == (j_.get("fi") or 0) + 1 and l_.get("fi") == j_.get("fi") and k_.get("playing") is False
          and l_.get("playing") is False, "frame index %r then %r, from %r" % (k_.get("fi"), l_.get("fi"), j_.get("fi")))
    ok, why = shows("M panel", panel=True)
    check("V12 live: H shows the honesty panel, with the stream's texts", ok, why)
    check("V12 live: H again shows the sheet as it was", R["N back from the panel"].get("texts") == l_.get("texts")
          and not R["N back from the panel"].get("panelKey"), "differs")
    o_, p_, n_ = R["O next scene"], R["P scene before"], R["N back from the panel"]
    if len(scenes) > 1:
        okp = o_.get("si") == 1 and o_.get("fi") == 0 and p_.get("si") == 0 and p_.get("fi") == 0
    else:
        # a stream of one scene: there is no next scene and none before, so both keys leave the frame shown
        okp = o_.get("si") == p_.get("si") == 0 and o_.get("fi") == p_.get("fi") == n_.get("fi")
    check("V12 live: PageDown shows the next scene's first frame, PageUp the scene before's (with one scene, "
          "neither moves)", okp,
          "scene index %r frame %r; then %r frame %r" % (o_.get("si"), o_.get("fi"), p_.get("si"), p_.get("fi")))
    q_ = R["Q playing again"]
    check("V12 live: Space plays again", q_.get("playing") is True and q_["sim"] > p_["sim"], q_.get("sim"))
    check_resources("V12 live, after every key", {"origin": q_.get("origin"), "resources": q_.get("res", [])})


def without_place(d):
    """A dump without what says where the page was loaded from (its origin and the resources it loaded)."""
    if isinstance(d, list):
        return [without_place(x) for x in d]
    return {k: v for k, v in d.items() if k not in ("resources", "origin")} if isinstance(d, dict) else d


def check_static(stream, shown):
    """V15 (PLAN.md decision 64): the static replay page that tools/static_replay.py makes of the stream, opened from
    the file with no server, draws every frame of every scene and every honesty panel as the served page does (the
    same dumps, apart from where the page came from), and loads nothing at all."""
    print("== V15: the static replay page ==")
    out = os.path.join(ROOT, "build", "viewer-static")
    os.makedirs(out, exist_ok=True)
    page = os.path.join(out, "replay-test.html")
    if os.path.exists(page):
        os.remove(page)
    r = subprocess.run([sys.executable, "-B", "-I", os.path.join(ROOT, "tools", "static_replay.py"), stream, page],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    check("V15 tools/static_replay.py made the static page", r.returncode == 0, r.stderr.strip())
    if r.returncode != 0:
        return
    for sc in shown:
        n = sc["rec"]["scene"]
        for at in ("all", "panel"):
            a, ea = dump(stream, n, at)
            b, eb = dump(page, n, at)
            same = a is not None and b is not None and without_place(a) == without_place(b)
            check("V15 scene %s, %s: the static page draws what the served page draws" % (n, at), same,
                  eb or ea or "the dumps differ")
            if isinstance(b, list):
                b = b[0] if len(b) == 1 else None
            check("V15 scene %s, %s: the static page loads nothing" % (n, at),
                  isinstance(b, dict) and b.get("resources") == [], (b or {}).get("resources") if isinstance(b, dict) else b)


def dump_play(stream, scene, times, speed):
    """The page played from the scene's start for each of times (ms), through headless.py dump with
    the at argument play:<ms>,<ms>,..."""
    return dump(stream, scene, "play:" + ",".join(str(t) for t in times), speed)


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    stream = sys.argv[1]
    if not os.path.isfile(stream):
        print("viewer-test: no such stream: %s" % stream)
        print("viewer-test: CANNOT RUN")
        return 2
    print("viewer-test: %s" % os.path.basename(stream))
    try:
        scenes = read_stream(stream)
    except (UnicodeDecodeError, ValueError) as e:
        check("the stream is UTF-8 JSON lines", False, str(e))
        scenes = []
    check("the stream has scenes", bool(scenes), len(scenes))
    check_page_source()
    try:
        for sc in scenes:
            check_scene(stream, sc)
        shown = [sc for sc in scenes if sc["frames"]]
        if shown:
            check_stopped(stream, shown)
        if shown:
            print("== pacing ==")
        for k in range(len(shown)):
            check_pacing(stream, shown, k)
        if shown:
            check_live(stream, shown)
        if shown:
            check_static(stream, shown)
    except CannotRun as e:
        print(str(e))
        print("viewer-test: CANNOT RUN")
        return 2
    print("viewer-test: %d passed, %d failed" % (passed, failed))
    print("viewer-test %s" % ("PASS" if failed == 0 else "FAIL"))
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
