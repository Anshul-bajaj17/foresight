#!/usr/bin/env python3
"""Foresight viewer reference frames. Same type system and palette as the
Trimaran viewer references. Four cars, one per row, each on its own copy of
the same street. Layout and style only: positions, speeds and reaction times
are placeholders; the held-out rates are from RESULTS-3."""

W, H = 1920, 1080
PAPER, PANEL, INK, MUTED = "#EEF1F3", "#F8FAFB", "#14202B", "#56636E"
MAG, GREEN, AMBER, RED = "#A3157A", "#1F7A3D", "#E0A100", "#C4161C"
ROAD, PARK, PARKW, RULE = "#D3DAE0", "#AFB9C1", "#97A2AB", "#C9D2D9"

X0, X1, SPAN = 500, 1250, 50.0          # road from 0 to 50 m
X = lambda m: X0 + m * (X1 - X0) / SPAN
GAP = 38.7                               # where the child comes out

o = []
add = o.append


def text(x, y, s, cls="note", anchor="start", fill=None):
    add(f'<text x="{x:.1f}" y="{y:.1f}" class="{cls}" text-anchor="{anchor}" fill="{fill or INK}">{s}</text>')


def line(x1, y1, x2, y2, stroke=INK, w=2, extra=""):
    add(f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{stroke}" stroke-width="{w}"{extra}/>')


def rect(x, y, w, h, fill="none", stroke="none", sw=0, rx=0):
    add(f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')


def road(T):
    rect(X0, T + 20, X1 - X0, 120, ROAD)
    line(X0, T + 62, X1, T + 62, "#FFFFFF", 3, ' stroke-dasharray="18 14"')
    line(X0, T + 104, X1, T + 104, "#FFFFFF", 1.5)
    line(X0, T + 140, X1, T + 140, MUTED, 3)
    for rear in (1.0, 6.4, 11.8, 17.2, 22.6, 28.0, 33.4, 39.6, 45.4):
        x = X(rear)
        w = min(X(rear + 4.4), X1) - x
        rect(x, T + 109, w, 26, PARK, rx=6)
        if w > 50:
            rect(x + w - 22, T + 112, 9, 20, PARKW, rx=2)


def car(front, T, braking=False, hit=False):
    xf, yc = X(front), T + 83
    rect(xf - 69, yc - 13, 69, 26, INK, RED if hit else "none", 3 if hit else 0, rx=7)
    rect(xf - 23, yc - 10, 10, 20, MUTED, rx=2)
    rect(xf - 61, yc - 9, 6, 18, MUTED, rx=2)
    if braking:
        rect(xf - 72, yc - 12, 5, 7, MAG)
        rect(xf - 72, yc + 5, 5, 7, MAG)


def person(m, y, fill=AMBER, k=1.0, arrow=False, ring=False):
    x = X(m)
    if ring:
        add(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="17" fill="none" stroke="{RED}" stroke-width="3"/>')
    add(f'<ellipse cx="{x:.1f}" cy="{y:.1f}" rx="{8.5*k:.1f}" ry="{6*k:.1f}" fill="{fill}" stroke="{INK}" stroke-width="1.5"/>')
    add(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{4.3*k:.1f}" fill="{INK}"/>')
    if arrow:
        line(x, y - 10, x, y - 30, AMBER, 3)
        add(f'<polygon points="{x-6:.1f},{y-27:.1f} {x+6:.1f},{y-27:.1f} {x:.1f},{y-37:.1f}" fill="{AMBER}"/>')


def tick(m, T, colour, label=None, dashed=False):
    x = X(m)
    line(x, T + 64, x, T + 102, colour, 3, ' stroke-dasharray="5 4"' if dashed else "")
    if label:
        text(x, T + 52, label, "tag", "middle", colour)


def gap_mark(front, T, label):
    a, b, y = X(front), X(GAP) - 9, T + 83
    line(a + 2, y, b, y, GREEN, 2.5)
    line(a + 2, y - 7, a + 2, y + 7, GREEN, 2.5)
    line(b, y - 7, b, y + 7, GREEN, 2.5)
    text((a + b) / 2, T + 52, label, "tag", "middle", GREEN)


def result(T, word, colour, block, detail):
    x = 1280
    if block:
        rect(x, T + 44, 0.68 * 36 * len(word) + 30, 48, colour)
        text(x + 14, T + 80, word, "out", fill="#FFFFFF")
    else:
        text(x, T + 80, word, "out", fill=colour)
    if detail:
        text(x, T + 122, detail, "statb")


RATES = [("18.0%", "14.9%", "1.8%"), ("16.6%", "13.7%", "2.1%"),
         ("16.4%", "12.9%", "72.2%"), ("14.8%", "8.3%", "2.0%")]
WHO = [("AI alone", "holds the AI's last command"),
       ("Quiet brake rule", "adds a lane brake rule"),
       ("Jumpy brake rule", "adds a time-to-collision rule"),
       ("Foresight", "runs the AI's reflex every 1 ms")]


def rates(i, T):
    for j, (v, xr) in enumerate(zip(RATES[i], (1600, 1690, 1790))):
        cls = "statb" if i == 3 else "stat"
        col = RED if (i == 2 and j == 2) else INK
        if col == RED:
            cls = "statb"
        text(xr, T + 40, v, cls, "end", col)


def sheet(name, head, rows, tag_left, ai_bar, speed, foot_left):
    del o[:]
    add(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">')
    add('<!-- Foresight viewer, style reference. Layout and style only: car positions, speeds and '
        'reaction times are placeholders; use the seed\'s recorded data. Held-out rates are from RESULTS-3. -->')
    add(f"""<defs><style>
text {{ font-family: Bahnschrift, "DIN Alternate", Roboto, "Arial Narrow", "Liberation Sans Narrow", sans-serif;
       font-variant-numeric: tabular-nums; font-stretch: 87%; }}
.title {{ font-size: 50px; font-weight: 700; }}
.tag   {{ font-size: 22px; }}
.side  {{ font-size: 30px; font-weight: 700; }}
.note  {{ font-size: 24px; }}
.out   {{ font-size: 36px; font-weight: 700; }}
.stat  {{ font-size: 26px; }}
.statb {{ font-size: 26px; font-weight: 700; }}
</style></defs>""")
    rect(0, 0, W, H, PAPER)
    scene, title, seed, common = head
    text(150, 52, scene, "tag", fill=MUTED)
    text(150, 108, title, "title")
    text(1790, 52, seed, "tag", "end", MUTED)
    text(1790, 82, "held-out test, a simulation", "tag", "end", MUTED)
    text(1790, 112, common, "tag", "end", MUTED)

    text(X0, 165, tag_left, "tag", fill=MUTED)
    if ai_bar:
        label, frac, due = ai_bar
        text(1030, 165, label, "tag", "end", MUTED)
        rect(1042, 151, 110, 16, PANEL, MUTED, 1.5)
        rect(1042, 151, 110 * frac, 16, MUTED)
        text(X1, 165, due, "tag", "end")
    if speed:
        text(720, 165, speed, "tag", fill=MUTED)
    text(1280, 165, "this run", "tag", fill=MUTED)
    text(1790, 165, "held-out test, % of runs", "tag", "end", MUTED)
    for lab, xr in (("child", 1600), ("object", 1690), ("phantom", 1790)):
        text(xr, 198, lab, "tag", "end", MUTED)

    for i, r in enumerate(rows):
        T = 220 + i * 200
        if i:
            line(150, T - 14, 1790, T - 14, RULE, 1.5)
        who, note = WHO[i]
        text(150, T + 40, who, "side")
        text(150, T + 74, note, "note", fill=MUTED)
        for k, (lab, val, col) in enumerate(r["stats"]):
            text(150, T + 118 + 32 * k, lab, "stat", fill=MUTED)
            text(330, T + 118 + 32 * k, val, "statb", fill=col)
        road(T)
        for m, colour, label, dashed in r.get("ticks", []):
            tick(m, T, colour, label, dashed)
        car(r["front"], T, r.get("braking", False), r.get("hit", False))
        r["person"](T)
        if r.get("gap"):
            gap_mark(r["front"], T, r["gap"])
        if i == 0 and r.get("seen") is not None:
            text(X(r["seen"]), T + 166, "child seen", "tag", "middle", MUTED)
        result(T, *r["result"])
        rates(i, T)

    for m in range(0, 51, 10):
        line(X(m), 984, X(m), 994, MUTED, 1.5)
        text(X(m), 1018, f"{m}" + (" m" if m == 50 else ""), "tag", "middle", MUTED)
    text(150, 1060, foot_left, "tag", fill=MUTED)
    text(1790, 1060, "1000 held-out runs per class", "tag", "end", MUTED)
    add('</svg>')
    open(f"viewer-reference/{name}", "w").write("\n".join(o))


SEEN = 29.7
# RESULTS-3's definition, as the viewer shows it (viewer/DESIGN.md 2.7); corrected on 1 December 2026 by the
# user's decision 36 (PLAN.md): the footer first read "... for a pedestrian who never stepped out"
FOOT = "phantom: braked at -5 m/s² or harder for 20 ms or more for a pedestrian who stays out of the path"
child_out = lambda T: person(GAP, T + 104, k=0.85, arrow=True)
child_in = lambda T: person(GAP, T + 86, k=0.85)
child_hit = lambda T: person(GAP, T + 86, RED, k=0.85, ring=True)
seen_tick = (SEEN, MUTED, None, True)

# Scene 1, while it happens: +0.12 s after the child is first seen.
sheet("foresight-scene1-running.svg",
      ("Scene 1 of 5", "A child steps out between parked cars", "seed 3000161",
       "21 of 1000 child runs end like this"),
      [dict(front=31.0, person=child_out, seen=SEEN, ticks=[seen_tick],
            stats=[("reacted", "not yet", MUTED)], result=("DRIVING", MUTED, False, "40 km/h")),
       dict(front=31.0, person=child_out, ticks=[seen_tick],
            stats=[("reacted", "not yet", MUTED)], result=("DRIVING", MUTED, False, "40 km/h")),
       dict(front=31.0, person=child_out, braking=True, ticks=[seen_tick, (30.7, MAG, "brake", False)],
            stats=[("reacted", "+92 ms", INK), ("braked by", "the rule", INK)],
            result=("BRAKING", MAG, False, "39 km/h")),
       dict(front=30.9, person=child_out, braking=True, ticks=[seen_tick, (30.2, MAG, "brake", False)],
            stats=[("reacted", "+41 ms", INK), ("braked by", "the reflex", INK)],
            result=("BRAKING", MAG, False, "38 km/h"))],
      "child seen +0.12 s", ("next AI command", 0.62, "in 38 ms"), "1/10 speed", FOOT)

# Scene 1, finished.
sheet("foresight-scene1-last.svg",
      ("Scene 1 of 5", "A child steps out between parked cars", "seed 3000161",
       "21 of 1000 child runs end like this"),
      [dict(front=GAP + 0.3, person=child_hit, hit=True, seen=SEEN,
            ticks=[seen_tick, (31.5, MAG, "brake", False)],
            stats=[("reacted", "+158 ms", INK), ("braked by", "the AI", INK)],
            result=("HIT", RED, True, "at 10 km/h")),
       dict(front=GAP + 0.3, person=child_hit, hit=True,
            ticks=[seen_tick, (31.5, MAG, "brake", False)],
            stats=[("reacted", "+158 ms", INK), ("braked by", "the AI", INK)],
            result=("HIT", RED, True, "at 10 km/h")),
       dict(front=GAP - 0.9, person=child_in, ticks=[seen_tick, (30.7, MAG, "brake", False)],
            gap="0.3 m",
            stats=[("reacted", "+92 ms", INK), ("braked by", "the rule", INK)],
            result=("STOPPED", GREEN, False, "0.3 m short")),
       dict(front=GAP - 1.5, person=child_in, ticks=[seen_tick, (30.2, MAG, "brake", False)],
            gap="0.9 m",
            stats=[("reacted", "+41 ms", INK), ("braked by", "the reflex", INK)],
            result=("STOPPED", GREEN, False, "0.9 m short"))],
      "finished", None, None, FOOT)

# Scene 2, finished: a pedestrian stands in the gap and never steps out.
stand = lambda T: person(GAP, T + 120)
sheet("foresight-scene2-last.svg",
      ("Scene 2 of 5", "A pedestrian waits in the gap", "seed 3060003",
       "262 of 382 standing-pedestrian runs end like this"),
      [dict(front=47.5, person=stand, stats=[("hard braking", "none", INK)],
            result=("DROVE ON", GREEN, False, "40 km/h")),
       dict(front=47.5, person=stand, stats=[("hard braking", "none", INK)],
            result=("DROVE ON", GREEN, False, "40 km/h")),
       dict(front=34.0, person=stand, ticks=[(27.4, AMBER, "brake", False)],
            stats=[("hard braking", "-6.4 m/s²", AMBER), ("braked by", "the rule", INK)],
            result=("PHANTOM", AMBER, True, "braked for no one")),
       dict(front=47.5, person=stand, stats=[("hard braking", "none", INK)],
            result=("DROVE ON", GREEN, False, "40 km/h"))],
      "finished", None, None, FOOT)
print("ok")
