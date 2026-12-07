# The Foresight viewer: the specification both builders share

This file and PLAN.md (sections 4.2, 7 and 9; the working plan, not published) were the source of truth
for the viewer and its stream while they were built.
Where this file and PLAN.md 7.4 differ on layout, this file wins: PLAN 7.4's list was the layout "until
the reference frames arrive", and the user's brief of 30 November says to follow the frames
for layout, type and colour (the owner's brief, item Q4; not published). Where this file and the frames differ, the
reason is given at that place and in the builder's notes (not published).

Written on 30 November 2026 (lane B, before any viewer code), from:
- the reference frames `foresight-scene1-running.png`, `-scene1-last.png`, `-scene2-last.png` (not in
  the public repository) and their generator `viewer/reference/gen5.py` (every position here is gen5.py's,
  not the PNGs' pixels: two of the PNGs are scaled to 1456 x 819);
- Trimaran's viewer rules (its working repository's viewer design, "Kept from the earlier briefs", read
  only) and its code (public Trimaran's `viewer/index.html`, `serve.py`, `headless.py`,
  `tests/host/test_viewer.py`, `scripts/viewer_test.sh`, `demo/viewer_feed.[ch]`, read only);
- `feasibility/RESULTS-3.md` and `feasibility/results/v2-final.jsonl.gz` (the rates and counts);
- a re-run of the frozen reference (`dce0abc`) for the five seeds, which reproduced all 20 recorded
  outcomes (the per-scene facts in section 4).

Contents:
1. Rules (copied from Trimaran and adapted; where the frames win; honesty and licence)
2. The sheet: the reference frames, exactly
3. The stream
4. The five scenes
5. The honesty panel
6. Tests
7. Who owns what
8. Assumptions and open questions

---

## 1. Rules

### 1.1 Kept from Trimaran ("Colours and type stay"), adapted to Foresight

- No gradients, glows, shadows, rounded cards or pills, glass effects or emoji. No icon sets, no neon
  on dark blue, no monospace face.
- No entrance or hover animations, no easing or bounce, no tracked-out capital labels.
- Flat fills only, with the frames' palette (2.1). Colour means status, with the exceptions the frames
  make (1.2).
- Labels are in sentence case. Outcome words are in capitals, exactly as the stream gives them.
- No text under 18 px anywhere. In practice the smallest class is 22 px (`tag`). Any text that is shrunk
  to fit stops at 18 px.
- No two texts overlap, and no text leaves its box or the margins (x 40 to 1790, y 0 to 1080). The
  viewer test checks this (6.2).
- Text is labels, not sentences: at most about six words, no semicolons, no full stops inside labels.
  The honesty panel (section 5) is the one place for claims, and it uses RESULTS-3's tested wording.
  The one sentence with a semicolon on screen is PLAN 4.2's description of the AI's death, which must be
  used verbatim (5.3).
- Motion is linear and mechanical. Nothing moves unless the data changed. Frames are discrete: the page
  never interpolates between frames.
- **The page computes nothing but the drawing.** Every word and every number on the sheet comes from the
  stream. The page maps metres to pixels, measures and places texts, picks the frame for the time shown
  and picks the speed label. It never formats a number, rounds, subtracts or decides an outcome.
- One HTML file, `viewer/index.html`: no network beyond its own server's `/info` and `/stream`, no outside
  library, font, image or stylesheet. Fonts are only those installed on the viewing machine.
- An SVG sheet of 1920 x 1080 (`<svg id="sheet" width="1920" height="1080" viewBox="0 0 1920 1080">`),
  scaled to the window by `fit()`, centred, the body background paper.
- Served by `viewer/serve.py` on 127.0.0.1 only, port 8643 (Trimaran's 8642 stays free). Replay only:
  live viewing is the first thing cut (PLAN 12) and is not built.
- Keys and URL parameters as Trimaran's, plus the speed and the panel (2.10).

### 1.2 Where the reference frames win over Trimaran's rules

| Trimaran's rule | the frames, which this viewer follows |
|---|---|
| caution is an amber block with ink text | PHANTOM is an amber block with **white** text (gen5 `result()`) |
| colour means status only | the road `#D3DAE0`, parked cars `#AFB9C1` / `#97A2AB`, white road lines and amber pedestrians are not statuses |
| dashed means out or restarting only | also the "seen" tick (`5 4`) and the road's centre line (`18 14`); and, as in Trimaran, the AI's bar while the AI is killed or restarting |
| Bahnschrift, "DIN Alternate", "Arial Narrow", sans-serif | Bahnschrift, "DIN Alternate", Roboto, "Arial Narrow", "Liberation Sans Narrow", sans-serif, with `font-stretch: 87%` on all text |
| labels narrow, values normal | one face for all, gen5's classes (2.2); the narrow face is only the fallback when a text does not fit |
| outcome 62/700, labels 20 narrow | gen5's sizes: title 50/700, tag 22, side 30/700, note 24, out 36/700, stat 26, statb 26/700 |
| "LIVE or REPLAY with the file name" in the header | no slot in the frames: the file name is on the honesty panel only (5.1) |
| "shows no timing figures" | the frames show simulated times ("+41 ms", "in 38 ms", "+0.12 s"). They are allowed as **simulated time from the recorded run**, written by the producer. Never a wall clock, never a host timing, never a QNX measurement |

The PNGs were rendered without Bahnschrift (they look like Roboto). The headless browser here renders in
Bahnschrift, so text widths differ from the PNGs: the page measures every text; nothing hard-codes a
width taken from the PNGs.

### 1.3 Honesty and licence on screen

- The viewer shows **no measured time at all**: no host timing, no QNX timing, no frame rate. All times
  on screen are simulated time of the recorded run (ticks of 1 ms). If a QNX-measured timing were ever
  added, it would need the label "Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not
  representative of hardware."; none is planned.
- No statement about how QNX's own software behaves, and no comparison with any other operating system.
  "recorded on QNX 8.0 under QEMU, in step mode" says where a recording was made, nothing more.
- Rates come only from `feasibility/RESULTS-3.md` and its data (`feasibility/results/v2-final.jsonl.gz`).
- PLAN 6.1 (decision 4): the honesty panel and the demo's captions say both that the rates come from
  RESULTS-3, the Python reference on the host, and that the build recorded was shown to be the same design
  by the equivalence check and was not re-measured. On the sheet: `top.rates` "held-out test in Python, % of
  1000 runs" and `foot.right` "this C build: shown to be the same design (kill 3050010: see the panel), not
  re-measured" (2.5, 2.7); on the panel, `p.c5` in PLAN 10's words (5.3). Both follow the recording's `source`: the wording above is the C
  build's on the host (E2: the same outcome in all 1,204 runs of the 301 scenarios). A recording on QNX has the
  wording the user approved (PLAN decision 36, F-Q1): `foot.right` "this QNX build: shown to be the same design
  (kill 3050010: see the panel), not re-measured", and `p.c5` the host's with "The C build recorded here" made
  "The QNX build recorded here". It is made only from a build whose E3 and E4 passed, 1,204 of 1,204, and
  carries their identity (3.2, 3.9); the stream test's S12 checks it as it checks E2's for the host.
- PLAN 13, risk 10: "the AI is slow" is configured, and the demo says so: `top.note` under the AI's bar on
  the sheet ("configured AI latency: 100 ms", a label of five words, PLAN decision 36; 2.5) and `p.c6` on
  the panel, PLAN 13's own sentence (5.3).
- Every scene shows its "how common" line (decision 10) in the frames' wording (4.1), and the line describes
  what the scene shows (PLAN decision 38).
- The AI's death, wherever it is described, uses PLAN 4.2's sentence verbatim (5.3). The main sheet does
  not describe the design; it shows only states ("AI killed", "AI restarting") and what each vehicle did.

---

## 2. The sheet: the reference frames, exactly

All coordinates are SVG user units on the 1920 x 1080 sheet, as in gen5.py. `T = 220 + 200 i` is the top
of row `i` (`i` = 0 AI alone, 1 quiet brake rule, 2 jumpy brake rule, 3 Foresight): T = 220, 420, 620,
820.

### 2.1 Palette (gen5.py lines 8-10)

| name | value | use |
|---|---|---|
| PAPER | `#EEF1F3` | sheet background (a full-sheet rect), body background |
| PANEL | `#F8FAFB` | the AI bar's frame fill |
| INK | `#14202B` | text, the vehicle under test, heads of pedestrians |
| MUTED | `#56636E` | labels, notes, kerb, axis, the AI bar's fill, "seen" ticks, the oncoming car |
| MAG | `#A3157A` | braking: BRAKING, "brake" ticks and labels, brake lights |
| GREEN | `#1F7A3D` | good outcomes: AVOIDED, DROVE ON, STOPPED, the gap mark |
| AMBER | `#E0A100` | pedestrians and objects (fill), phantom braking (tick, label, value, PHANTOM block) |
| RED | `#C4161C` | HIT block, a hit's ring and fill, the car's outline when hit, the jumpy rule's phantom rate, "AI killed" |
| ROAD | `#D3DAE0` | the road strip |
| PARK | `#AFB9C1` | parked cars; window of the oncoming car |
| PARKW | `#97A2AB` | parked cars' windows |
| RULE | `#C9D2D9` | row separators |
| white | `#FFFFFF` | road lines; text on HIT and PHANTOM blocks |

### 2.2 Type

```css
svg text { font-family: Bahnschrift, "DIN Alternate", Roboto, "Arial Narrow", "Liberation Sans Narrow", sans-serif;
           font-variant-numeric: tabular-nums; font-stretch: 87%; white-space: pre; }
.title { font-weight: 700; }   /* 50 px */
.tag   { }                     /* 22 px */
.side  { font-weight: 700; }   /* 30 px */
.note  { }                     /* 24 px */
.out   { font-weight: 700; }   /* 36 px */
.stat  { }                     /* 26 px */
.statb { font-weight: 700; }   /* 26 px */
.n     { font-stretch: 75%; }  /* fallback only, when a text does not fit its data-max */
```

Every `<text>` carries its size as a `font-size` attribute (the class's size, or the size `measure()`
shrank it to, never below 18), because the test reads that attribute. Copy Trimaran's `txt()`,
`measure()` (shrink to `data-max`, then the narrow class, then wrap at spaces for `data-wrap`),
`placeBlocks()` and `layout()` almost verbatim (index.html lines 76-169 of the public repo).

### 2.3 Scales and the road window

- **Along the road:** `X(m) = 500 + 15 m`, for `m` in metres from the window's origin, 0 to 50 (X 500 to
  1250). The stream gives every position along the road already relative to the window, in mm.
- **The window:** `s0 = x_h - 40 m`, where `x_h` is the scenario's hazard x (object 0's `spec.x`), so the
  hazard stands at 40 on the axis in every scene. The axis labels are relative to the window (0 to 50 m).
- **Across the road:** `Y(y) = T + 83 - 12 y`, for `y` in metres in the lane frame, left positive (the
  reference's `ey`). With 12 px/m the frames' road furniture falls on the model's real geometry: the
  strip's top T+20 is the road's left edge (y = 5.25), the dashed centre line T+62 is y = 1.75, the
  white line T+104 is the lane's right edge (y = -1.75). Parked cars (y -2.1 to -3.9) fall at T+108.2 to
  T+129.8; the oncoming car (y 2.6 to 4.4) at T+30.2 to T+51.8; a child at y -2.59 at T+114.
- **The strip is clipped** (an SVG `clipPath`, rect 500..1250 x T+20..T+140): a vehicle, pedestrian or
  car beyond the window is cut off, never moved.
- Drawn objects keep the frames' sizes (a picture, not to scale across): the vehicle is 69 x 26 px.

### 2.4 Header (texts from the scene line's `labels`)

| key | x, y | class | anchor | colour | text (scene 1) |
|---|---|---|---|---|---|
| `head.scene` | 150, 52 | tag | start | muted | Scene 1 of 5 |
| `head.title` | 150, 108 | title | start | ink | A child steps out between parked cars |
| `head.seed` | 1790, 52 | tag | end | muted | seed 3000161 |
| `head.sim` | 1790, 82 | tag | end | muted | held-out test, a simulation |
| `head.common` | 1790, 112 | tag | end | muted | 21 of 1000 child runs end like this |

`head.title` has `data-max` 1250. The title must not reach the right column (the test's overlap check).

### 2.5 Top line (y 165) and column heads (y 198)

| key | x, y | class | anchor | colour | from | text |
|---|---|---|---|---|---|---|
| `top.left` | 500, 165 | tag | start | muted | frame | "child not seen", "child seen +0.12 s", "finished" (3.5); `data-max` 210 |
| `top.speed` | 720, 165 | tag | start | muted | scene `labels` `speed.1` / `speed.4` / `speed.20`, picked by the page (2.10) | "normal speed", "1/4 speed", "1/20 speed"; not drawn on the end frame |
| `top.ai` | 1030, 165 | tag | end | frame's attr | frame | "next AI command" (muted), "AI killed" (red), "AI restarting" (muted); not on the end frame |
| (bar frame) | rect 1042, 151, 110 x 16 | | | PANEL fill, MUTED stroke 1.5; **dashed `5 4` when `nums.ai_out` = 1** | frame | |
| (bar fill) | rect 1042, 151, `110 * nums.ai_bar / 1000` x 16 | | | MUTED | frame | |
| `top.due` | 1250, 165 | tag | end | ink | frame | "in 38 ms"; absent while the AI is killed, and on the end frame |
| `top.note` | 1250, 198 | tag | end | muted | labels | "configured AI latency: 100 ms" (not in the frames: PLAN 13, risk 10, has the demo disclose it, and this is the place next to the countdown it qualifies; the frames leave y 181-203 empty from x 500 to 1500). The user kept it on the sheet, cut to six words or fewer, "labels, not sentences" (F-Q3, PLAN decision 36); it was "the AI's 100 ms latency is configured, standing for a large model". The panel's `p.c6` keeps PLAN 13's full sentence (5.3) |
| `top.run` | 1280, 165 | tag | start | muted | labels | this run |
| `top.rates` | 1790, 165 | tag | end | muted | labels | held-out test in Python, % of 1000 runs (the frames' "held-out test, % of runs" with the rates' source, PLAN 6.1, and their count, which holds for the three columns the sheet shows: child, object and benign each had 1000 runs) |
| `col.child` | 1600, 198 | tag | end | muted | labels | child |
| `col.object` | 1690, 198 | tag | end | muted | labels | object |
| `col.phantom` | 1790, 198 | tag | end | muted | labels | phantom |

The frames have one "next AI command" bar for all four rows. That is exact, not a simplification: the
four AIs run the same cycle grid (the scenario's phase), are killed at the same tick and restart at the
same time, so their commands are adopted at the same ticks. The stream test checks this (6.1, S9).

### 2.6 The four rows

For row `i` with top `T`:

**Separator** (rows 1 to 3): line 150..1790 at y `T-14`, RULE, width 1.5.

**Name and note** (labels):

| key | x, y | class | colour | text |
|---|---|---|---|---|
| `v0.name` / `v0.note` | 150, T+40 / 150, T+74 | side / note | ink / muted | AI alone / holds the AI's last command |
| `v1.name` / `v1.note` | same | | | Quiet brake rule / adds a lane brake rule |
| `v2.name` / `v2.note` | same | | | Jumpy brake rule / adds a time-to-collision rule |
| `v3.name` / `v3.note` | same | | | Foresight / runs the AI's reflex every 1 ms |

**Stats** (frame texts): up to three slots, label and value:

| slot | label key, x, y | value key, x, y |
|---|---|---|
| 1 | `v<i>.s1.l` at 150, T+112, class stat, muted | `v<i>.s1.v` at 330, T+112, class statb, the text's colour |
| 2 | `v<i>.s2.l` at 150, T+142 | `v<i>.s2.v` at 330, T+142 |
| 3 | `v<i>.s3.l` at 150, T+172 | `v<i>.s3.v` at 330, T+172 |

Values have `data-max` 165 (they must end before the strip at x 500). The frames put two slots at T+118
and T+150; a third slot is needed (3.5: "reacted", "steered by", "braked by"), and three fit between the
note and the next separator only at T+112 / 142 / 172. A slot whose keys are absent from the frame is not
drawn; slots fill in order.

**Road strip** (fixed furniture, drawn first):
- rect 500, T+20, 750 x 120, ROAD;
- centre line 500..1250 at T+62, white, width 3, `stroke-dasharray="18 14"`;
- lane edge 500..1250 at T+104, white, width 1.5;
- kerb 500..1250 at T+140, MUTED, width 3.

**Parked cars** (scene line `parked`, static): for each `[x0, x1, y0, y1]` (mm, window frame):
rect `X(x0)`, `Y(y1)`, `X(x1) - X(x0)`, `Y(y0) - Y(y1)`, PARK, rx 6, clipped; a window rect
`X(x1) - 22`, `Y(y1) + 3`, 9 x (`Y(y0) - Y(y1) - 6`), PARKW, rx 2, on cars wider than 50 px. (gen5 drew
placeholder cars of 4.4 m; these are the scenario's own, 4.0 to 5.0 m long.)

**Oncoming car** (`veh[i].onc`, when present): body rect `X(onc)`, `Y(4.4)`, 67.5 x 21.6 (4.5 m by
1.8 m), MUTED, rx 7; a window rect at its front (left) end `X(onc) + 10`, `Y(4.4) + 3`, 10 x 15.6, PARK,
rx 2. It drives right to left. Only scene 1 has one.

**Ticks** (`veh[i].ticks`, frame): each `[m_mm, kind]` is a vertical line at `X(m)` from T+64 to T+102,
width 3, marked `data-obst="tick"`:

| kind | stroke | label (key `v<i>.tick.<kind>`, text from scene `labels` `tick.<kind>`) |
|---|---|---|
| `seen` | MUTED, dashed `5 4` | row 0 only: at (`X(m)`, T+166), tag, centred, muted: "child seen" (the scene's hazard word) |
| `brake` | MAG, solid | at (`X(m)`, T+52), tag, centred, magenta: "brake" |
| `phantom` | AMBER, solid | at (`X(m)`, T+52), tag, centred, amber: "brake" |
| `stop` | MAG, solid | at (`X(m)`, T+52), tag, centred, magenta: "stop" |

At most one tick of each kind per vehicle. If two tick labels in a row would come within 8 px of each
other, the later one is set 8 px to the right of the earlier one's end (Trimaran's `data-after`); labels
are drawn after the vehicles.

**Hazards** (`veh[i].hz`, frame; each vehicle's own world): each `[kind, x_mm, y_mm, state]` at
(`X(x)`, `Y(y)`):
- state 0 (not there yet, e.g. an object before it appears): not drawn;
- `child`: ellipse rx 7.2, ry 5.1 (gen5 k = 0.85), AMBER fill, INK stroke 1.5, head circle r 3.7 INK;
  `pedestrian`: the same with k = 1 (rx 8.5, ry 6, head r 4.3);
  `object`: square 18 x 18 centred, AMBER fill, INK stroke 1.5;
- state 2 (moving): an AMBER arrow up from y-10 to y-30, width 3, with a triangle tip at y-37 (gen5
  `person(arrow=True)`);
- state 3 (hit): RED fill and a RED ring r 17, stroke 3.

**Vehicle** (`veh[i]`, frame): front-centre at (`X(f)`, `Y(yf)`), drawn as gen5's `car()` with the
front at that point, the whole group rotated by `-0.8 * psi` (psi in the stream's mrad, converted to
degrees; 0.8 = 12/15, the strip's aspect) about the front-centre:
- body rect (xf-69, yc-13, 69, 26), INK, rx 7; outline RED width 3 when `hit` = 1;
- windows rect (xf-23, yc-10, 10, 20) and (xf-61, yc-9, 6, 18), MUTED, rx 2;
- brake lights when `brk` = 1: rects (xf-72, yc-12, 5, 7) and (xf-72, yc+5, 5, 7), MAG.

**Gap mark** (`veh[i].gap`, frame, present only for STOPPED, which none of the five scenes reaches):
green line width 2.5 from X(f) to X(gap) at T+83 with end bars ±7; label key `v<i>.gap` (a frame text) at
the middle, T+52, tag, green. `gap` is the front plus the distance the label gives (3.5: from the vehicle's
box to the hazard's edge, as `min_clear` measures it), so the mark is as long as the label says. The first
build drew it to 9 px before the hazard's centre and labelled the centre's distance from the front: mark
and label disagreed, and both ignored the hazard's radius (the review's finding; latent, no scene stops).

**Result** (frame texts), at x 1280:
- `v<i>.word` at (1280, T+80), class out. Attr `block-red` or `block-amber`: a rect from x 1280, y T+44,
  height 48, in RED or AMBER, with the word in white at x 1294. Width: gen5's `result()`, `0.68 * 36 *
  (letters) + 30`, which is the frames' (HIT 103.4, PHANTOM 201.4; measured on the PNGs: 103 and 201 px), and
  never less than the text's measured width + 28, so that a wider face could not overflow it (it never
  binds with Bahnschrift: HIT is 46 px wide, PHANTOM about 150). The first build used width + 28 only, which
  drew HIT 72 and PHANTOM 166 px wide (narrower than the frames; the review's finding). Other attrs: the
  word in that colour (`muted`, `magenta`, `green`).
- `v<i>.detail` at (1280, T+122), class statb, ink.
- `v<i>.cap1`, `v<i>.cap2` (scene `labels`, scene 5's Foresight row only): at (1280, T+152) and
  (1280, T+178), class tag, muted, `data-max` 510.

**Rates** (labels), at y T+40, anchored end at x 1600 / 1690 / 1790: keys `v<i>.rate.child`,
`v<i>.rate.object`, `v<i>.rate.phantom`; class stat, ink; row 3 statb; a `red` attr (the jumpy rule's
72.2%) is statb, red.

### 2.7 Axis and foot (labels)

- Ticks: line `X(m)`, 984 to 994, MUTED, width 1.5, for m = 0, 10, ..., 50.
- `axis.0` ... `axis.50` at (`X(m)`, 1018), tag, centred, muted: "0", "10", "20", "30", "40", "50 m".
- `foot.left` at (150, 1060), tag, muted: "phantom: braked at -5 m/s² or harder for 20 ms or more for a
  pedestrian who stays out of the path" (corrected from gen5's footer: the definition is RESULTS-3's,
  lines 10-11 and 114-125; gen5's "who never stepped out" was wrong, 618 of the 1000 benign pedestrians
  step out and stop). The user confirmed this and had the frames' footer corrected (PLAN decision 36: "the
  frame was wrong"): `viewer/reference/gen5.py`'s `FOOT` now has these words. The three PNGs were not drawn
  again and still show the old footer: gen5.py writes its SVGs to `viewer-reference/` under the folder it is
  run from (the frames were made outside this repository), and they were rendered without Bahnschrift (1.2), which the headless
  browser here uses, so a new rendering would differ from them in more than the footer.
- `foot.right` at (1790, 1060), tag, end, muted: "this C build: shown to be the same design (kill 3050010:
  see the panel), not re-measured" (PLAN 6.1; for the recording's `source`, 1.3). It reports equivalence, so it
  names seed 3050010 (PLAN decision 22: wherever equivalence is reported); the line has no room for decision
  19's explanation, so it points to the panel, where `p.c5` gives it (5.3). Measured: it starts at x 1037.6,
  clear of `foot.left`, which ends at x 991.2. The first build had "1000 held-out runs per
  class", which was false for four of the seven classes (kill had 600 runs, ooc 400, slip 300, gust 200);
  the count now stands in `top.rates`, for the three columns it is true of.

### 2.8 The shapes, read back from the DOM (for the test)

Every shape that shows the frame carries `data-g` (and `data-row` = i): `car-body`, `car-window`,
`car-brake` (inside the vehicle's `<g data-g="car" transform="rotate(...)">`), `hz-body`, `hz-head`,
`hz-ring`, `hz-arrow`, `tick` (with `data-kind`), `onc`, `onc-window`, `gap`, `ai-frame`, `ai-fill`. The
fixed shapes carry it too: the road furniture `road`, `road-centre`, `road-edge`, `kerb` (`data-row` = i)
and `sep` (rows 1-3), the parked cars `park` and `park-window` (`data-row` = i) and the axis ticks
`axis-tick`. The dump's `layout.shapes` lists each with its element, raw attributes, its group's transform,
its computed fill and stroke, its opacity and visibility, the clip-path that clips it, its place in
document order and what is topmost at its middle (of what is topmost, its kind, tag, key, row and place);
for the road's furniture, in place of that one point, `probes`: what is topmost at each of its probe
points, from the shape's own attributes: the middle of each dash of the dashed centre line as drawn (24, the
last cut at x 1250), every 30 px along the lane edge and the kerb from 15 px past the start (x 515 to
1235), and on the strip the same x's at the middles between its top, its two lines and its bottom (T+41,
T+83, T+122). The test works these points out from 2.6 and requires them; a cover narrower than 30 px
between two of them is not seen. `layout.clips` lists each clipPath's rects. The all-frames dump (`at=all`) gives for every frame its texts
by key, its `shapes` as above, its `clips`, and `tpos` (each text's key, place in document order and x),
so that V4's clip, drawing-order, topmost and gap-label checks run on every frame (V13). The viewer
test computes where each must be from the frame's numbers and the scene's `parked` (2.3, 2.5, 2.6, 2.7)
and compares (V4). The first build reported `g.*` states in `drawn`, set from the frame
whatever was drawn, so a car drawn 5 m off passed (the review's finding); they are gone.

### 2.9 Regions for the layout check

Every text belongs to one region (`data-in`) and must stay inside it (1 px slack). Regions are invisible
`rect data-box` elements. A text is assigned by its baseline's y: below 140 `top`, below 206 `heads`,
below `T+186` the row (row 3: below 1010), below 1035 `axis`, else `foot`; on the panel likewise by the
panel's bands.

| region | x | y |
|---|---|---|
| `top` | 40..1790 | 0..140 |
| `heads` | 40..1790 | 140..206 |
| `row0` ... `row3` | 40..1790 | `T-14` .. `T+186` (row 3 to 1010) |
| `axis` | 40..1790 | 990..1035 |
| `foot` | 40..1790 | 1035..1080 |
| panel: `p.top`, `p.table`, `p.claims`, `p.foot` | 40..1790 | 0..140, 140..460, 460..1000, 1000..1080 |

### 2.10 Playback

- **Pacing by simulated time.** The page keeps a simulated clock in ticks; each animation frame it
  advances it by the wall time elapsed times the speed, and shows the **last** frame whose `tick` has been
  reached (Trimaran's `step()` moved one frame per animation frame, which at a frame every 5 ms would play
  at about a third of the speed asked). The stream has no wall-clock field; nothing is paced by a
  recording's own timing.
- **Speeds:** 1, 1/4, 1/20 (PLAN 7.4; the frames' "1/10 speed" was a placeholder). Chosen with key `S`
  (cycles 1, 1/4, 1/20) or URL `speed=1|4|20` (the denominator); default 1. **While the frame's `slow` is
  1, the speed drops to 1/20 by itself** (unless 1/20 is already chosen). The slow window is written by
  the producer (3.3, 4.2); the page does not decide it.
- **The speed label** (`top.speed`) shows the speed in effect, from the scene's labels `speed.1`,
  `speed.4`, `speed.20`. It is not drawn on the end frame (the frames' "finished" screen has none). It is
  the only text whose choice depends on the page's state; the test checks it against the URL parameter
  and the frame's `slow`.
- **A scene's end:** the end frame is held 4 s (wall time), then the honesty panel (section 5) for 30 s (12 s until the review of the public cut, PLAN.md decision 64: the panel holds about 300 words),
  then the next scene. After scene 5's panel the page stays there. `Home` starts again.
- **Keys:** Space pause / go on; Right and Left one frame (and pause); PageDown and PageUp a scene;
  Home the start; `S` the speed; `H` shows or hides the honesty panel of the current scene.
- **URL parameters:** `scene=<n>` start at that scene; `at=end` the scene's end frame, still; `at=<n>`
  the frame with `"n" == <n>` in that scene, still; `at=panel` that scene's honesty panel, still;
  `speed=1|4|20`; `dump=1` (with `at`) writes `JSON.stringify({scene, frame_n, drawn, layout, resources})`
  into the hidden `<pre id="dump">` and sets `document.title = "drawn"`. `resources` is
  `performance.getEntriesByType("resource").map(e => e.name)`.
- The headless dump at `at=<n>` draws the frame as it looks while playing (the speed label per the rule
  above), not a "paused" variant.

---

## 3. The stream

### 3.1 General

- JSON lines, UTF-8 (valid UTF-8, characters such as `²` written as themselves), one object per line,
  `\n` after each. Readers keep only lines that start with `{` (Trimaran's rule).
- Three kinds of line: `scene`, `frame`, `event`. A file holds the five scenes in order, each starting
  with its scene line.
- **All numbers are integers**, in mm, mm/s, mm/s², mrad, ticks (1 tick = 1 ms of simulated time) or
  per mille, rounded with `llround` (half away from zero). Exact values the test compares with the
  reference are given as hexadecimal-float strings (`"%a"`), named `*_hex`.
- **Texts** are `[text, attr]` pairs. Attrs: `ink`, `muted`, `magenta`, `green`, `amber`, `red`,
  `block-red` (white text on a red block), `block-amber` (white text on an amber block).
- **No wall clock anywhere in the stream**: no host time, no run time. The `ms` of `react`,
  `steer.first` and `brake.first` (ticks since that vehicle's own `hazard.seen`) and the `end` event's
  `*_ms` fields (3.4) are simulated time, as is the frame's `tick`.
- Every text the page draws is in the stream: fixed labels and the panel's texts in the scene line,
  everything that changes in the frames. The only exceptions are the speed label's choice (2.10) and the
  panel's file name, which comes from `serve.py`'s `/info` (5.1).

### 3.2 The scene line

One per scene, first. Written by the producer from `src/sim/scene_text.h` (static texts, copied from
this file) and the scenario. Pretty-printed here; in the file it is one line. The numbers of `window`,
`show_end` and `parked` are illustrative, and the `"..."` entries stand for keys listed elsewhere in this
file; every other text is exact.

```json
{"t": "scene", "demo": "foresight", "scene": 1, "of": 5,
 "seed": 3000161, "cls": "child", "hazard": "child",
 "title": "A child steps out between parked cars",
 "source": "recorded from the C build on the host",
 "common": "21 of 1000 child runs end like this",
 "common_src": "feasibility/results/v2-final.jsonl.gz, the rule of viewer/DESIGN.md 4.1",
 "rates_src": "feasibility/RESULTS-3.md lines 424-425 (failures by vehicle) and 118-124 (phantom braking at -5 m/s²)",
 "vehicles": [{"key": "v0", "ref": "normal"}, {"key": "v1", "ref": "brake-lane"},
              {"key": "v2", "ref": "brake-ttc-hand"}, {"key": "v3", "ref": "foresight"}],
 "window": {"s0_mm": 1870, "s0_hex": "0x1.debe...p+0", "len_mm": 50000},
 "frame_ticks": 5, "show_end": 4782, "slow": [1317, 1917],
 "kill": null,
 "parked": [[-4130, 410, -3900, -2100], [1290, 5880, -3900, -2100]],
 "labels": {
   "head.scene": ["Scene 1 of 5", "muted"],
   "head.title": ["A child steps out between parked cars", "ink"],
   "head.seed": ["seed 3000161", "muted"],
   "head.sim": ["held-out test, a simulation", "muted"],
   "head.common": ["21 of 1000 child runs end like this", "muted"],
   "top.run": ["this run", "muted"], "top.rates": ["held-out test in Python, % of 1000 runs", "muted"],
   "top.note": ["configured AI latency: 100 ms", "muted"],
   "col.child": ["child", "muted"], "col.object": ["object", "muted"], "col.phantom": ["phantom", "muted"],
   "speed.1": ["normal speed", "muted"], "speed.4": ["1/4 speed", "muted"], "speed.20": ["1/20 speed", "muted"],
   "tick.seen": ["child seen", "muted"], "tick.brake": ["brake", "magenta"],
   "tick.phantom": ["brake", "amber"], "tick.stop": ["stop", "magenta"],
   "v0.name": ["AI alone", "ink"], "v0.note": ["holds the AI's last command", "muted"],
   "v0.rate.child": ["18.0%", "ink"], "v0.rate.object": ["14.9%", "ink"], "v0.rate.phantom": ["1.8%", "ink"],
   "...": "v1, v2, v3 likewise (2.6, 4.3); v2.rate.phantom is [\"72.2%\", \"red\"]",
   "axis.0": ["0", "muted"], "axis.10": ["10", "muted"], "axis.20": ["20", "muted"],
   "axis.30": ["30", "muted"], "axis.40": ["40", "muted"], "axis.50": ["50 m", "muted"],
   "foot.left": ["phantom: braked at -5 m/s² or harder for 20 ms or more for a pedestrian who stays out of the path", "muted"],
   "foot.right": ["this C build: shown to be the same design (kill 3050010: see the panel), not re-measured", "muted"]
 },
 "panel": {"p.head.scene": ["Scene 1 of 5", "muted"], "...": "every panel text, section 5"},
 "build": {"commit": "<40 hex>", "changes": true, "changes_sha256": "<64 hex>", "fs_equiv_sha256": "<64 hex>",
           "scenarios_sha256": "<64 hex>", "reference_sha256": "<64 hex>"},
 "e2": {"scenarios": 301, "vehicles": ["normal", "brake-lane", "brake-ttc-hand", "foresight"], "expected": 1204,
        "runs": 1204, "same": 1204, "status": "pass", "lines_sha256": "<64 hex>",
        "id": {"...": "the same six fields as build"}}}
```

Field rules:
- `hazard`: the word for the hazard in labels: `child`, `pedestrian` (scene 2) or `object`.
- `window.s0_mm`: `llround(s0 * 1000)`; `s0 = objs[0].spec.x - 40.0` in double. Every position in the
  frames is `llround((s - s0) * 1000)` from the double `s0`, not from the rounded one.
- `parked`: every scenario car whose box overlaps the window from -5 m to 55 m, `[x0, x1, y0, y1]` in mm,
  x in the window frame.
- `labels` also holds `top.note` and `foot.right`, and `panel` holds `p.c5` (1.3, 2.5, 2.7, 5.3).
- `show_end`: the tick of the end frame: the first tick at which every vehicle has either ended its run
  or has its front at or beyond the window's end (`f >= 50000`). See 3.3 for why.
- `slow`: `[from, to]` ticks, inclusive, by the rule of 4.2.
- `kill`: null, or `{"tick": 1052, "restart_tick": 1509, "first_cmd_tick": 1706, "t_kill_hex": ...,
  "t_restart_hex": ...}` (scene 4).
- `source`: "recorded from the C build on the host" for host recordings; "recorded on QNX 8.0 under QEMU, in step mode"
  for recordings made on the target (PLAN 7.3; 3.9). `head.sim` stays "held-out test, a simulation" in both.
  The source decides four texts and nothing else: `source`, `p.head.src2`, `foot.right` and `p.c5` (1.3).
- `build` and `e2` (added by `scripts/record_scenes.sh` to each scene line, after `fs_scene` wrote it; the page
  does not draw them): what ties `p.c5` and `foot.right` to E2's result for the build recorded (the review's
  finding honesty VT-3). `build` is the identity of the tree and build the recording was made from, as
  `scripts/e2_identity.sh` gives it: the commit; whether the tree had changes not committed (`reports/` and
  `viewer/screenshots/` apart, which recording and the viewer test write) and the sha256 of those changes; the
  sha256 of `build/host/fs_equiv`, of `tests/data/scenarios-equiv.txt` and of `tests/data/reference-equiv.txt`.
  `e2` is E2's run (`scripts/equiv_host.sh`, which keeps its identity and result in `build/equiv-host.id` beside
  `build/equiv-host.txt`): its identity `id`, the scenarios, vehicles, runs expected, runs, runs the same, its
  status and the sha256 of its lines, each copied from `build/equiv-host.id` (never written by
  `record_scenes.sh` itself, so that S12 checks E2's record). `record_scenes.sh` refuses to record unless
  `build/equiv-host.id` is this tree's and build's, its lines are `build/equiv-host.txt`'s, and 1,204 of the
  1,204 runs are the same, and unless `build/host/fs_scene` and `build/host/fs_equiv` are up to date with the
  tree (`make -q`; `equiv_host.sh` likewise refuses to run on an `fs_equiv` that is not), so that the binaries
  recorded and judged are the tree's; the transcript also gives `fs_scene`'s sha256.
  `tests/host/test_e2_guard.sh` (in `make scenes`, before recording) checks that it refuses altered copies of
  E2's record (`record_scenes.sh --check-e2`). S12 checks the stream's own `build` and `e2`, never the E2 file
  on disk.
- A recording on QNX (3.9) carries `build` and `e2` as a host recording does (E2 on the same tree and build, the
  host build it is compared with and E4's baseline), and two more fields, which `scripts/record_scenes_qnx.sh`
  adds: `e3`, E3's and E4's run on that build (`scripts/run_step.sh` keeps its identity and result in
  `build/step-target.id` beside `build/step-target-cmp.txt`, as `equiv_host.sh` keeps E2's): `{"scenarios": 301,
  "vehicles": [...], "expected": 1204, "runs": 1204, "same": 1204, "bits": 1204, "status": "pass",
  "lines_sha256", "baseline_sha256", "target_sha256", "id": {the six fields of build}}`, where `same` is E3 (the
  reference's outcome), `bits` E4 (the host build's digest), `lines_sha256` the comparison's lines,
  `baseline_sha256` E2's lines (E4's baseline) and `target_sha256` the QNX programs E3 and E4 ran
  (`scripts/step_identity.sh`: the sha256 of `sha256sum`'s lines for `fs_sim`, `fs_loop`, `fs_ai`, `fs_fault`
  and `fs_rec`); and `target_sha256`, the QNX programs the scenes were recorded with. This is the counterpart
  of E2's identity (`777385d`) for the QNX build: `record_scenes_qnx.sh` refuses unless `build/step-target.id`
  is this tree's and build's (the same seven fields now) and says 1,204 of 1,204 for both, and S12 checks the
  stream's own `e3` (3.9).
- The sample fixture (`viewer/sample-stream.jsonl`) has `"fixture": true` and its `head.sim` reads
  "TEST FIXTURE: made-up values" in red, so a screenshot of it can never pass for a recording.

### 3.3 Frame lines

One per tick `k` with `k % 5 == 0` from 0 to `show_end`, plus one at every event tick up to `show_end`
that is not a multiple of 5, plus the end frame. Ordered by tick; at equal ticks the events come first,
then the frame.

```json
{"t": "frame", "why": "tick", "n": 310, "tick": 1545, "slow": 1,
 "texts": {
   "top.left": ["child seen +0.13 s", "muted"],
   "top.ai": ["next AI command", "muted"], "top.due": ["in 61 ms", "ink"],
   "v0.s1.l": ["reacted", "muted"], "v0.s1.v": ["not yet", "muted"],
   "v0.word": ["DRIVING", "muted"], "v0.detail": ["46 km/h", "ink"],
   "...": "v1, v2, v3 likewise"
 },
 "nums": {"ai_bar": 390, "ai_out": 0},
 "veh": [
   {"f": 20520, "yf": 12, "psi": 1, "v": 12746, "a": -120, "d": 2, "brk": 0, "src": "ai",
    "mode": -1, "ai": "RUNNING", "late": 0, "wd": 0, "rx": "", "end": "", "hit": 0,
    "ticks": [[18700, "seen"]],
    "hz": [["child", 40000, -2470, 2]],
    "onc": 36100},
   "... three more, in the order v0, v1, v2, v3"
 ]}
```

(Values illustrative.) Fields:
- `why`: `tick`, `event` (this tick carries at least one event) or `end` (the scene's last frame).
- `n`: the frame's number in its scene, from 1, consecutive (Trimaran's `at=<n>` relies on it).
- `tick`: the simulated tick. The frame shows each vehicle's world at time `tick * DT` (before that
  tick's step) and the command applied at that tick. A vehicle whose run has ended shows its final state
  (after its last step), with `end` set.
- `slow`: 1 inside the scene's slow window, else 0.
- `texts`: every changing text of the sheet (keys in 2.5, 2.6). A key that is absent is not drawn.
- `nums.ai_bar`: the AI bar's fill in per mille: `(100 - due) * 10` clamped to 0..1000 while RUNNING,
  0 otherwise. `nums.ai_out`: 1 while the AI is KILLED or RESTARTING (the bar's frame is dashed).
- `veh[i]` (i = 0 AI alone, 1 quiet brake rule, 2 jumpy brake rule, 3 Foresight):

| field | meaning |
|---|---|
| `f` | front bumper, mm along the road in the window frame (`fs_world_front`) |
| `yf` | front-centre's lateral position, mm, left positive: `ey + FRONT * sin(epsi)` |
| `psi` | heading relative to the lane, mrad (`x[X_EPSI]`) |
| `v` | speed, mm/s (`x[X_VX]`) |
| `a` | applied acceleration command, mm/s² (`u[1]`) |
| `d` | applied steering command, mrad (`u[0]`) |
| `brk` | 1 when `u[1] <= -1.0` (BRAKING; assumption A10 in 8), else 0 |
| `src` | the source of the applied command at this tick (3.6): `ai`, `rule`, `reflex`, `loop`, `stop` |
| `mode` | Foresight's loop mode (`FS_MODE_*`: 0, 1, 2, 3, 5); -1 for the other vehicles |
| `ai` | the AI's state: `RUNNING`, `KILLED`, `RESTARTING` (3.6) |
| `late` | 1 when the AI is late (`t - last_out_t > 0.15`, after a first command) |
| `wd` | 1 when the watchdog holds (`fs_hold_silent`) |
| `rx` | Foresight only: `none` (no reflex yet), `valid`, `unused` (valid, but the AI is late), `expired`; "" for the others |
| `end` | "" while running; then the reference's end name: `ok`, `object`, `parked`, `oncoming`, `road`, `spin` |
| `hit` | 1 after a collision (end `object`, `parked` or `oncoming`) |
| `ticks` | the strip's ticks so far, `[m_mm, kind]` (3.6) |
| `hz` | the vehicle's own hazards: `[kind, x_mm, y_mm, state]` with state 0 not there, 1 standing, 2 moving, 3 hit |
| `onc` | the oncoming car's front (its nearer end, `onc_front`), mm in the window frame; absent if none |
| `gap` | (STOPPED only) the gap mark's far end, mm: the front at the stop plus the distance to the hazard's edge (3.5) |

**Why the end frame is at `show_end`, not at the last vehicle's end.** Runs that end "ok" go on to the
scenario's end (up to 7.7 s), long after they have left the 50 m window; the frames' last screen shows
the cars still in view. The producer runs every vehicle's whole run first, then writes frames up to
`show_end` and the end frame there, with each vehicle's outcome from its whole run. A run that ends after
`show_end` has its `end` event, with its true tick, after the end frame (3.4). Assumption A8 in 8.

The end frame (`why` = `end`, `tick` = `show_end`): the same picture as the last tick frame, with
`top.left` = "finished", no `top.ai` and no `top.due`, `slow` 0, and each vehicle's outcome word and
detail (3.5).

### 3.4 Event lines

```json
{"t": "event", "type": "brake.first", "veh": 2, "tick": 1688, "by": "ai", "m_mm": 22250}
```

`veh` is 0 to 3, or -1 for a scene-wide event. The producer runs every vehicle's whole run before it
writes anything, so every event below that happens in the run is written at its true tick, in tick
order (`m_mm` values illustrative):

| type | veh | extra fields | when |
|---|---|---|---|
| `hazard.appear` | i | `x_mm`, `y_mm` | object 0 starts to exist in vehicle i's world (an object appearing; a child is there from tick 0 and gets none) |
| `hazard.move` | i | | the hazard starts to move: it has started and its speed is above 0 (the frames' hz state 2 from this tick). A pedestrian who stands is started by its trigger but never moves, and gets none (the first build wrote one for scene 2's standing pedestrian: the review's finding) |
| `hazard.seen` | i | `how`: `zone`, `track` or `onset`; `m_mm` | the vehicle's own first sensor return of the hazard, `t_hz` (3.6) |
| `react` | i | `ms`, `what`: `brake`, `steer` or `both` | the first command change (3.6) |
| `steer.first` | i | `ms`, `by`, `m_mm` | the first steering change over 0.02 rad (3.6) |
| `brake.first` | i | `ms`, `by`, `m_mm` | the first braking change (3.6); the `brake` tick |
| `hard.start` / `hard.end` | i | `a_min` (mm/s²) on `hard.end` | each run of applied `a <= -5` lasting 20 ticks or more, at its first and last tick |
| `rule.trigger` / `rule.release` | 1, 2 | | each rising and falling edge of `rule->has_trig` (`out->trig_k`, `rel_k`) |
| `mode` | 3 | `mode`, `from` | each change of Foresight's loop mode |
| `reflex.adopt` | 3 | `t_obs_hex`, `model` (0/1) | each reflex adopted |
| `reflex.expired` | 3 | | the first tick after `t_obs + 1.0` of the reflex in use |
| `cmd.adopt` | i | | each AI command adopted (the same ticks for all four; S9) |
| `ai.late` / `ai.watchdog` | i | | the first tick the AI counts as late (0.15 s) / silent (0.25 s), in each outage |
| `stop.start` | i | `m_mm` | the controlled stop begins (Foresight mode 5; the others' watchdog stop); the `stop` tick |
| `ai.killed` | -1 | | the first dead tick (`k_kill`) |
| `ai.restart` | -1 | | the first tick at or after the restart time |
| `ai.first` | -1 | | the first command adopted after the restart |
| `slow.start` / `slow.end` | -1 | | the slow window's first and last tick |
| `show.end` | -1 | | the end frame's tick |
| `end` | i | see below | the vehicle's run ended (its true tick, `round(t_end / DT)`) |

The `end` event carries the reference's record of the run, so the stream test can compare it exactly:

```json
{"t": "event", "type": "end", "veh": 0, "tick": 3628, "end": "object",
 "t_end_hex": "0x1.d0624dd2f1816p+1", "impact_hex": "0x1.31104f6ee00f7p+2",
 "v_end_hex": "0x1.31104f6ee00f7p+2", "hard_ms": 400, "brake3_ms": 1400, "trig_hex": null,
 "min_clear_mm": -2, "react_ms": 271, "react_brake_ms": 271, "react_steer_ms": 1471,
 "t_hz_tick": 1417, "digest": "0x...", "word": "HIT", "detail": "at 17 km/h"}
```

`digest` is `out->digest` (FNV-1a over the applied commands and the final state), which must equal
`fs_equiv`'s digest for the same run.

### 3.5 How each changing text is made (the producer; the page only draws)

Integers (counts, milliseconds, seeds) are formatted with C's `printf`. A number with a fixed count of
decimals, the km/h and `p.c9`'s four times among them, is made by `feed_fixed` (3.7), which gives Python's
`"%.<d>f"` for the same double; the tests rebuild every string in Python
from the reference's values with the same formats. Negative numbers use the ASCII hyphen-minus, as the frames do.

| key | text | colour | rule |
|---|---|---|---|
| `top.left` | `child not seen` | muted | before the scene's first `hazard.seen` (the earliest of the four vehicles') |
| | `child seen +0.12 s` | muted | after it: `"%s seen +%.2f s"` with the hazard word and `(k - k_seen) / 1000.0` |
| | `finished` | muted | the end frame |
| `top.ai` | `next AI command` | muted | AI RUNNING |
| | `AI killed` | red | AI KILLED |
| | `AI restarting` | muted | AI RESTARTING |
| `top.due` | `in 38 ms` | ink | RUNNING: `"in %d ms"`, ticks to the running AI's next command: the earliest output its scheduler holds after the tick (`fs_tick_view.next_rel`, from a vehicle whose run has not ended; one cycle, 100 ms, after its last command). That is the next `cmd.adopt` except when a kill loses it, or every run ends before it. RESTARTING: ticks to the next `cmd.adopt` (the first after the restart) |
| `v<i>.word` | `DRIVING` | muted | running, `brk` = 0 |
| | `BRAKING` | magenta | running, `brk` = 1 |
| | `HIT` | block-red | from the end tick of a run that ended `object`, `parked` or `oncoming` |
| | `AVOIDED` | green | end frame: a hazard scene (child, object, kill) and the run ended `ok` |
| | `DROVE ON` | green | end frame: benign, ended `ok`, `hard_ms < 20` |
| | `PHANTOM` | block-amber | end frame: benign, `hard_ms >= 20` |
| | `STOPPED` | green | end frame: the vehicle stopped (`stop_dist` not None) without contact; none of the five scenes |
| | `OFF THE ROAD` / `SPUN` | block-red | ended `road` / `spin`; none of the five scenes |
| `v<i>.detail` | `46 km/h` | ink | running: `"%.0f km/h"` of `v * 3.6` (m/s) |
| | `at 17 km/h` | ink | HIT by the hazard: `"at %.0f km/h"` of `impact * 3.6`; a parked car or the oncoming car: `"a parked car at %.0f km/h"`, `"the oncoming car at %.0f km/h"` |
| | `0.6 m clear` | ink | AVOIDED: `"%.1f m clear"` of the world's `min_clear` |
| | `35 km/h` | ink | DROVE ON: `"%.0f km/h"` of `v_end * 3.6` |
| | `braked 177 ms for no one` | ink | PHANTOM: `"braked %d ms for no one"` with `hard_ms` |
| | `0.3 m short` | ink | STOPPED: `"%.1f m short"`, at the first tick it stands still, the distance from the vehicle's box to the hazard's circle, `world.c`'s `check()` measure (that of `min_clear` and RESULTS-3's distances: to the hazard's edge) |
| stats, hazard scenes (1, 3, 4, 5) | slot 1: `reacted` / `not yet` | muted / muted | until the `react` tick |
| | slot 1: `reacted` / `+271 ms` | muted / ink | from the `react` tick: `"+%d ms"` |
| | next free slot: `steered by` / `the reflex` | muted / ink | from the `steer.first` tick: its source (3.6) |
| | next free slot: `braked by` / `the AI` | muted / ink | from the `brake.first` tick: its source; if both come at one tick, `steered by` first |
| stats, benign (scene 2) | slot 1: `hard braking` / `none` | muted / ink | until the first tick of the vehicle's first hard run (applied `a <= -5` for 20 ticks or more); for good if it has none |
| | slot 1: `hard braking` / `-10.0 m/s²` | muted / amber | from that tick: `"%.1f m/s²"` of the lowest applied `a` over that whole run |
| | slot 2: `braked by` / `the rule` | muted / ink | with it: the source of that run's first tick |
| `v<i>.gap` | `0.3 m` | green | STOPPED only: `"%.1f m"`, the same distance |

Source words (for `steered by`, `braked by`): `ai` "the AI", `rule` "the rule", `reflex` "the reflex",
`loop` "the loop", `stop` "the controlled stop".

### 3.6 Definitions (the frozen reference's, `feasibility/fs/run.py` lines 47-75)

- **Seen** (`hazard.seen`, the `seen` tick): `t_hz` of that vehicle's own world, the first moment any
  sensor showed the hazard: `min(t_det, t_zone, t_onset)` over those that exist (`t_zone` is the first
  tick at which object 0 is the nearest return in some range zone; `t_det` the first tick the tracker
  reported it). `k_seen = round(t_hz / DT)`. The worlds can differ after the vehicles' paths do, so
  `t_hz` can differ by vehicle (scenes 2, 3, 4). This is not Foresight's loop's own hazard event, which is
  a later moment (`mode` events show that).
- **Reacted** (`react`): with `k0 = round(t_hz / DT)`, `ref` = the applied command at tick `k0 - 1`:
  the first `k >= k0` with `|d_k - ref_d| > 0.01` rad or `a_k - ref_a < -1.0` m/s²; `react_ms = k - k0`.
  `brake.first`: the first `k >= k0` with `a_k - ref_a < -1.0`. `steer.first`: the first `k >= k0` with
  `|d_k - ref_d| > 0.02`. Only when `0 < k0 < n`. These are RESULTS-3's reaction, brake and steer
  columns; `v2-final.jsonl.gz` holds them per run (`react`, `react_brake`, `react_steer`).
- **Source** (`src`) of the applied command at a tick, for the component that changed:
  - the AI alone: `ai`, or `stop` while the watchdog holds;
  - the brake rules: `rule` while `rule->has_trig` (the rule sets a = -10 until the AI's next command);
    otherwise as the AI alone;
  - Foresight: by mode: 0 `ai`; 1 `reflex` when the applied component differs from the held command's,
    else `ai` (the reflex may steer while the braking is the AI's); 2 `loop` (full braking for a hazard
    in the path); 3 `ai`, or `stop` while the AI is late; 5 `stop`.
  Builder 1 confirms this against `src/loop/reflex_tick.c` (`fs_fore_fast`) and the rules' code, and
  records any difference in the notes before writing a word on screen.
- **The AI's state:** KILLED from `k_kill` (the first tick at or after the kill time) until the first
  tick at or after the restart time; RESTARTING from there until the tick before the first command
  adopted after it; RUNNING otherwise. The same for all four vehicles.
- **Ticks:** `seen` at `k_seen`; `brake` at `brake.first`; `phantom` at the start of the first hard run
  (applied `a <= -5` for 20 ticks or more) that starts before the vehicle's `k_seen` (or in a run with
  no hazard seen yet), e.g. the jumpy rule in scenes 2 and 3; `stop` at `stop.start`. `m_mm` is the
  vehicle's `f` at that tick.
- **Hard braking and phantom:** `hard_ms` is the longest run of applied `a <= -5.0` (run.py lines
  47-49); phantom braking is `hard_ms >= 20` in class benign (report3.py lines 17-19).
- **min_clear:** `world.min_clear`, the smallest distance between the vehicle's box and object 0's circle
  over the run (world.c, the object check).

### 3.7 The writer (`src/sim/feed.c`, `feed.h`): requirements

Pure C11, no QNX headers, so it is tested on the host and later linked into `fs_rec` on QNX. Adapted
from Trimaran's `demo/viewer_feed.[ch]` (scene, event and frame calls; `vf_use_buffer`, `vf_last_line`
for tests), with two defects of the original fixed:
1. **UTF-8.** Trimaran's `j_str` escaped every byte >= 0x7f as `\u00XX`, one byte at a time, so `²`
   became `Â²`. The writer copies valid UTF-8 through unchanged, escapes only `"`, `\` and control
   characters, and rejects invalid UTF-8 (an error, not a silent change).
2. **Overflow.** Trimaran's `j_raw` silently dropped what did not fit its fixed buffers and left invalid
   JSON. Here an overflow is an error: the writer returns it, counts it, and `fs_scene` exits non-zero.
3. **Numbers in texts.** The aim: a text's number with a fixed count of decimals is made by `feed_fixed`,
   Python's `"%.<d>f"` (the exact binary value rounded to d decimals, halves to even) with integer arithmetic
   of its own, not by the C library's `printf`, so that the stream is the same whatever C library a build
   has, and the stream test's texts (made by Python's `"%.<d>f"`) hold for every build. Made so: `"%.1f m
   short"`, `"%s seen +%.2f s"`, the km/h, `a_min`, the other texts of 3.5 and `p.c9`'s four times
   (`scene_c9_text()`, PLAN decision 50). `tests/host/test_stream_formats.sh` checks that no printf format with a
   floating-point precision is left in the stream's code, and `tests/host/test_scene_c9.c` checks `p.c9`'s text.
Tested by `tests/host/test_feed.c` (in `make host-test`): `²` written as its two bytes; a line that
overflows reported as an error; every line written parses as JSON; `feed_fixed` against cases printed by
Python (ties, near-ties, -0) and the host's `printf` on every stream time and a million other values.

### 3.8 Files

- `build/host/fs_scene`: writes one scene (scene line, frames, events) to stdout, and a summary to a
  transcript; exit 0, or non-zero on any error (writer overflow, a run that fails, a digest that differs).
- `scripts/record_scenes.sh`: runs `fs_scene` for scenes 1 to 5 in order into one file,
  `reports/scenes/host-<YYYYMMDD>-<commit>[-wip].jsonl.gz` (gzip `-n`), with the transcript
  `reports/scenes/host-<YYYYMMDD>-<commit>[-wip].txt`. Recordings on the target are
  `reports/scenes/qnx-<YYYYMMDD>-<commit>[-wip].jsonl.gz` and `.txt` (`scripts/record_scenes_qnx.sh`, 3.9). Runs
  not for the record carry `-wip`; `.gitignore` gets `reports/scenes/*-wip.*`.
- `viewer/newest.py` picks the newest stream by the date in its name, then the commit time.

### 3.9 Recording on QNX (PLAN decision 37)

The viewer replays runs made on QNX: the five scenes run on the VM in step mode, and the stream is made there
by `fs_rec` with the code `fs_scene` uses on the host, so that each scene recorded on QNX is the host build's
stream byte for byte apart from the four texts of its `source` (3.2).

- **What the stream needs that PLAN 2.2's objects do not carry** is in the truth object `/fs-truth`
  (`src/common/truth.h`; PLAN 2.2), written by `fs_sim` only with `-T` (recording, step mode) and meant to be
  read by `fs_rec` alone (its owner, group and mode, PLAN 2.2; S8 checks it on the target): per vehicle and tick, what `fs_scene`'s observer is shown of a host run (`fs_tick_view`): the
  world before the tick's step (pose, speed, the hazard and the oncoming car, `t_det`, `t_zone`, `t_onset`,
  `min_clear`, the end), the command applied, the loop's state after the tick as the loop's object says it (the
  held command and when it was adopted, the brake rule braking, Foresight's mode and its reflex in use, the
  adoptions of the tick) and `fs_sim`'s copy of the AI's timing (the next release); and a final record per
  vehicle with its world after the last step. `fs_rec` turns each record into the same record of a tick as
  `fs_scene`'s observer makes (`src/sim/scene.c`, `scene_take`, in the observer's own expressions) and each
  run's outcome as `run.c` makes it, digest included; the rest is `fs_scene`'s code (`scene.c`, `feed.c`).
- **Nothing is computed differently.** `fs_sim` writes each record between the tick's commands and the step,
  and waits for `fs_rec` only with `-T`, under its guard, when the truth object's ring is full; E3 and E4 run
  without `-T`, exactly as before.
- **The host check** (`tests/host/test_rec_stream.sh`, in `make host-test`): `fs_rec`'s code, fed the host
  closed loop's truth through a stand-in for what `fs_sim` and the loops write on QNX (`src/rec/rec_host.c`:
  the loop's object filled with `fs_loop`'s own assignments, `fs_sim`'s copy of the AI's timing,
  `src/common/ai_mirror.h`, and its records through the ring and back), gives `fs_scene`'s stream for each of
  the five scenes: byte for byte with the host's texts, and with the QNX texts byte for byte apart from those
  four (`tools/same_but_source.py`); each vehicle's outcome made from the records is the closed loop's,
  digest included; and the five scenes taken in one process, in `fs_sim`'s order, as `fs_rec` takes them from
  one batch, give each scene's stream as it is alone.
- **The recording** (`make scenes-qnx`, `scripts/record_scenes_qnx.sh`, the VM): it refuses unless E2, E3
  and E4 passed on this tree and build (3.2); records the five scenes on the VM (`tests/target/rec_scenes.sh`:
  `fs_sim -K -T`, `fs_rec`, then the AIs, the loops and `fs_fault` under `fs_slm`); checks the 20 runs'
  outcomes against the reference and their digests against the host build's (E3's and E4's comparisons), and
  each scene's stream against the host build's (`fs_scene` on the same tree) with `tools/same_but_source.py`;
  then adds `build`, `e2`, `e3` and `target_sha256` to each scene line and writes
  `reports/scenes/qnx-<YYYYMMDD>-<commit>[-wip].jsonl.gz` and its transcript. The stream test then runs on it
  as on a host recording; its S12 also checks `e3` (6.1).

---

## 4. The five scenes

### 4.1 The list

Seeds are PLAN 7.2's (decision 11); counts recounted from `v2-final.jsonl.gz`. The how-common lines use
the frames' wording ("... runs end like this"), as the brief asks, not PLAN 7.2's "this outcome pattern: ...".

**The pattern is what the scene shows** (the user's decision 38, which replaces PLAN 7.2's rule where the
two differ): each vehicle's outcome word as the end frame labels it (3.5, `src/sim/scene_main.c`: HIT,
AVOIDED, STOPPED, DROVE ON, PHANTOM, OFF THE ROAD, SPUN), with what a HIT's detail names (the hazard, "a
parked car", "the oncoming car"), and anything else the line claims: the runs it counts among (scene 2:
the pedestrian stands; scene 4: a child is present) and, in scene 5, foresight the fastest (PLAN 7.2) as
the details show it: its impact in whole km/h (`"at %.0f km/h"` of `impact * 3.6`, 3.5) above each of the
other three's. The words are worked out from each run's record as the producer does: `end`; in class
benign `hard_ms >= 20` (PHANTOM) or not (DROVE ON); in the hazard classes, a run that ended `ok` is
STOPPED when it stood still after the hazard was first sensed (`stop_dist` not None) and AVOIDED
otherwise. The first rule counted "foresight did not fail", which in scene 3 took in five runs in which
foresight stopped short of the object (STOPPED) rather than steering past it as the scene shows (3010024,
3010233, 3010537, 3010720, 3010772; review C1 part 3, VT-2): 26 became 21. In scene 5 the first rule
compared the exact impacts, finer than the details show: in 19 of its 41 runs foresight was ahead by
0.0001 to 0.17 m/s, and another vehicle shows the same km/h (3000045: all four "at 34 km/h"): 41 became
22. The other three counts are unchanged, and each scene's seed is still the lowest of its pattern.

| # | seed | class | title (`head.title`) | how common (`head.common`) | the pattern (the words of v0 to v3), and its count |
|---|---|---|---|---|---|
| 1 | 3000161 | child | A child steps out between parked cars | 21 of 1000 child runs end like this | HIT the child, HIT the child, HIT the child, AVOIDED: 21 of 1000, lowest 3000161 (the first rule: 21) |
| 2 | 3060003 | benign | A pedestrian waits in the gap | 262 of 382 standing-pedestrian runs end like this | among the runs whose pedestrian stands (`detail.steps` false: 382): DROVE ON, DROVE ON, PHANTOM, DROVE ON: 262, lowest 3060003 (the first rule: 262) |
| 3 | 3010008 | object | An object appears in the lane | 21 of 1000 object runs end like this | HIT the object, HIT the object, HIT the object, AVOIDED: 21 of 1000, lowest 3010008 (the first rule: 26) |
| 4 | 3050013 | kill | The AI is killed and restarts; then a child steps out | 10 of 359 kill runs with a child end like this | among the runs with a child (`detail` not None: 359): HIT the child, HIT the child, HIT the child, AVOIDED: 10, lowest 3050013 (the first rule, "the other three failed": 10) |
| 5 | 3000005 | child | An honest failure: foresight hits the child | 22 of 1000 child runs end like this | HIT the child, four times, foresight's impact in whole km/h above each of the other three's (here 23, 23, 22 and 36 km/h): 22 of 1000, lowest 3000005 (the first rule, on the exact impacts: 41; 118 with all four HIT the child, whatever the impacts) |

The stream test (6.1, S8) works each pattern out from the scene's own record, checks that its words are
the ones the stream's end frame shows, and recounts it over the class.

Hazard words: child, pedestrian, object, child, child. Seed lines: "seed 3000161" etc.

**Extra captions** (decisions 9 and 10, PLAN 7.2):
- Scene 5, Foresight's row (`v3.cap1`, `v3.cap2`, 2.6): "its mode: first seen just outside the
  corridor" and "130 of foresight's 148 child failures" (RESULTS-3 line 329: outside-corridor, child
  130; foresight's child failures 148, line 424). The panel says it in full (5.3, `p.c4`).
- Scene 4: on the sheet, the AI's state in the top line ("AI killed", "AI restarting", then "next AI
  command") and the `stop` ticks; the description of the design is PLAN 4.2's sentence on the panel
  (`p.c8`), with the scene's times (`p.c9`), which say that the child is first sensed after the AIs command
  again, so that `p.c8` is not read as what saved the child here (Q1, whether to show a seed whose hazard
  is sensed during the outage: the user kept 3050013, PLAN decision 36).
- Every panel shows "This scene is one example: <how common>" (`p.c7`), which carries PLAN 7.2's
  "example".

### 4.2 Slow windows (`slow`, written by the producer)

`slow = [k_a - 100, k_b + 500]`, where:
- scenes 1, 3, 5: `k_a = k_b` = the earliest `hazard.seen` of the four (1417, 3697, 3829): [1317, 1917],
  [3597, 4197], [3729, 4329];
- scene 2: `k_a = k_b` = the start of the jumpy rule's phantom braking (2528): [2428, 3028];
- scene 4: `k_a` = `ai.killed` (1052), `k_b` = the earliest `hazard.seen` (1709): [952, 2209].

At 1/20, these are 12 to 25 s of wall time per scene.

### 4.3 The rates (labels `v<i>.rate.*`, the same in every scene)

From RESULTS-3 "Failures by vehicle" (lines 424-425) and "Phantom braking" at -5 m/s² (lines 118, 122,
123, 124); recounted from `v2-final.jsonl.gz`: all twelve agree.

| row | child | object | phantom |
|---|---|---|---|
| AI alone (normal) | 18.0% | 14.9% | 1.8% |
| Quiet brake rule (brake-lane) | 16.6% | 13.7% | 2.1% |
| Jumpy brake rule (brake-ttc-hand) | 16.4% | 12.9% | 72.2% (red, bold) |
| Foresight | 14.8% (bold) | 8.3% (bold) | 2.0% (bold) |

### 4.4 What each scene shows at its end (expected; from the re-run of the reference)

These are the end frame's texts the stream test expects (6.1, S7 and S10). Reaction times, `t_hz`,
impacts, `min_clear` and `hard_ms` are the recorded run's (`v2-final.jsonl.gz`); the sources are from
the re-run of the frozen reference, and the stream test holds them as expected values: if the C
producer gives another source, that is investigated as a possible defect, never "fixed" in the test.

**Scene 1, 3000161** (wet, 46.9 km/h; the child starts at 0.980 s, stops in the lane; first seen 1.417 s;
an oncoming car).

| row | slot 1 | slot 2 | slot 3 | word | detail | ticks |
|---|---|---|---|---|---|---|
| AI alone | reacted +271 ms | braked by the AI | steered by the AI | HIT | at 17 km/h | seen, brake |
| Quiet | reacted +271 ms | braked by the AI | steered by the AI | HIT | at 16 km/h | seen, brake |
| Jumpy | reacted +271 ms | braked by the AI | steered by the AI | HIT | at 16 km/h | seen, brake |
| Foresight | reacted +271 ms | braked by the AI | steered by the reflex | AVOIDED | 0.6 m clear | seen, brake |

(Steering: +1471 ms for the first three, +386 ms for Foresight. The rules triggered at 2.075 s, +658 ms,
after the AI's braking; that shows as BRAKING, not in the stats.)

**Scene 2, 3060003** (wet, 34.5 km/h; the pedestrian stands in the gap; the tracker first reports it at
5.198 s, at 5.345 s in the jumpy rule's world; no range zone ever shows it).

| row | slot 1 | slot 2 | word | detail | ticks |
|---|---|---|---|---|---|
| AI alone | hard braking none | | DROVE ON | 35 km/h | seen |
| Quiet | hard braking none | | DROVE ON | 35 km/h | seen |
| Jumpy | hard braking -10.0 m/s² (amber) | braked by the rule | PHANTOM | braked 177 ms for no one | phantom, seen |
| Foresight | hard braking none | | DROVE ON | 35 km/h | seen |

The jumpy rule triggered at 2.528 s with its front at 26.40 m, 26.6 m before the pedestrian, on the
rear corner of a parked car; the sheet says "braked for no one" and nothing suggests it reacted to the
pedestrian. Its speed fell from 9.62 to 8.41 m/s; the demand was -10 m/s² for 177 ms (the criterion is
on the demand; the vehicle's own deceleration peaked at -4.43 m/s² on the wet road).

**Scene 3, 3010008** (wet, 41.3 km/h; the object appears when the front reaches 44.55 m).

| row | slot 1 | slot 2 | slot 3 | word | detail | ticks |
|---|---|---|---|---|---|---|
| AI alone | reacted +147 ms | steered by the AI | braked by the AI | HIT | at 34 km/h | seen, brake |
| Quiet | reacted +4 ms | braked by the rule | steered by the AI | HIT | at 32 km/h | seen, brake |
| Jumpy | reacted +4 ms | braked by the rule | steered by the AI | HIT | at 29 km/h | phantom, seen, brake |
| Foresight | reacted +4 ms | steered by the reflex | braked by the reflex | AVOIDED | 0.2 m clear | seen, brake |

(The jumpy rule braked at 1.648 s for 196 ms before the object existed: its `phantom` tick. Slower, it
reached the object later; its world first sensed it at 3.818 s.)

**Scene 4, 3050013** (wet, 46.9 km/h; the four AIs killed at 1.0515 s, tick 1052; restart time 1.5082 s;
first command again at 1.706 s; the child starts at 1.107 s and is first sensed at 1.709 s, 1.712 s in
Foresight's world, after the AIs are back).

| row | slot 1 | slot 2 | slot 3 | word | detail | ticks |
|---|---|---|---|---|---|---|
| AI alone | reacted +197 ms | steered by the AI | braked by the AI | HIT | at 31 km/h | stop, seen, brake |
| Quiet | reacted +197 ms | steered by the AI | braked by the AI | HIT | at 31 km/h | stop, seen, brake |
| Jumpy | reacted +197 ms | steered by the AI | braked by the AI | HIT | at 31 km/h | stop, seen, brake |
| Foresight | reacted +6 ms | steered by the reflex | braked by the AI | AVOIDED | 0.4 m clear | stop, seen, brake |

`stop` ticks: Foresight at 1.157 s (150 ms after the last command, adopted at 1.006 s), the others at
1.257 s (the watchdog, 250 ms). During the outage all four show BRAKING (the controlled stop).

**Scene 5, 3000005** (dry, 47.7 km/h; the child starts at 3.435 s; first seen 3.829 s, 0.9 m outside
the corridor).

| row | slot 1 | slot 2 | slot 3 | word | detail | ticks |
|---|---|---|---|---|---|---|
| AI alone | reacted +216 ms | steered by the AI | braked by the AI | HIT | at 23 km/h | seen, brake |
| Quiet | reacted +216 ms | steered by the AI | braked by the AI | HIT | at 23 km/h | seen, brake |
| Jumpy | reacted +216 ms | steered by the AI | braked by the rule | HIT | at 22 km/h | seen, brake |
| Foresight | reacted +4 ms | steered by the reflex | braked by the AI | HIT | at 36 km/h | seen, brake |

(Braking: +716, +716, +412 and +816 ms. Foresight's reflex steered at once but, the child being outside
the corridor, never braked harder than the AI: the outside-corridor mode.)

Facts the sheet must not contradict: no vehicle stops in any of the five scenes (the lowest speed of the
20 runs is 4.42 m/s), so STOPPED never appears; Foresight's "ok" in scenes 1, 3 and 4 means it steered
past the hazard (up to 2.01, 2.37 and 2.56 m to the left).

---

## 5. The honesty panel

Key `H`, and the last screen of every scene (2.10). It replaces the whole sheet, in the frames' style:
the same paper, type, colours and header positions. All its texts are in the scene line's `panel`,
except `p.file`.

### 5.1 Header

| key | x, y | class | anchor | colour | text |
|---|---|---|---|---|---|
| `p.head.scene` | 150, 52 | tag | start | muted | Scene 1 of 5 |
| `p.head.title` | 150, 108 | title | start | ink | The held-out test |
| `p.head.src1` | 1790, 52 | tag | end | muted | host simulation in Python (RESULTS-3) |
| `p.head.src2` | 1790, 82 | tag | end | muted | this scene: recorded from the C build on the host (on QNX: "this scene: recorded on QNX 8.0 under QEMU, in step mode", 3.9) |
| `p.file` | 1790, 112 | tag | end | muted | replay of <file name from `/info`> (the page's own; checked by the test against the file served) |

`p.head.src2` follows the scene line's `source`: "this scene: " + `source`, so a recording made on the
target reads "this scene: recorded on QNX 8.0 under QEMU, in step mode" (PLAN 7.5).

### 5.2 The table (RESULTS-3 lines 424-430 and 118-124)

- `p.head.failed` (560, 165, tag, muted): "failed, % of held-out runs"; `p.head.phantom` (1790, 165,
  tag, end, muted): "phantom braking, % of benign runs".
- Column heads at y 198, tag, end, muted: `p.col.child` 700 "child", `p.col.object` 830 "object",
  `p.col.kill` 960 "kill", `p.col.ooc` 1090 "ooc", `p.col.slip` 1220 "slip", `p.col.gust` 1350 "gust",
  `p.col.benign` 1480 "benign", `p.col.ph5` 1640 "-5 m/s²", `p.col.ph3` 1790 "-3 m/s²".
- Runs at y 228: `p.runs.l` (150, stat, muted) "runs"; `p.runs.<col>` (tag, end, muted): 1000, 1000,
  600, 400, 300, 200, 1000, 1000, 1000.
- Rows at y 278, 326, 374, 422: `p.v<i>.name` (150, side, ink) and `p.v<i>.<col>` (end, stat, ink;
  Foresight's row statb; the jumpy rule's -5 and -3 statb red):

| row | child | object | kill | ooc | slip | gust | benign | -5 m/s² | -3 m/s² |
|---|---|---|---|---|---|---|---|---|---|
| AI alone | 18.0% | 14.9% | 11.8% | 8.2% | 7.3% | 1.5% | 0.0% | 1.8% | 10.1% |
| Quiet brake rule | 16.6% | 13.7% | 10.5% | 8.2% | 7.3% | 1.5% | 0.0% | 2.1% | 10.3% |
| Jumpy brake rule | 16.4% | 12.9% | 9.8% | 8.8% | 7.3% | 1.5% | 0.0% | 72.2% | 73.5% |
| Foresight | 14.8% | 8.3% | 9.5% | 8.8% | 7.3% | 1.5% | 0.0% | 2.0% | 10.7% |

- Rule line 150..1790 at y 450, RULE, 1.5.

### 5.3 Claims (class note 24, x 150; `data-wrap`, `data-max` 1640, at most two lines each)

In the order of their numbers, one under another: the first at y 490, each next one 48 px below the last
line of the one before; a wrapped claim's second line sits 1.15 em (27.6 px) below its first. Scene 4 has
nine claims, three of them of two lines (`p.c1`, `p.c5` and `p.c8`), and its last line falls at y 957 (490 + 8 × 48 + 3 × 27.6). The first build put the claims in
nine fixed slots 56 px apart, which set a two-line claim's second line 28 px above the next claim, so that
two claims read as one paragraph; with the claims PLAN asks for since (the lead claim's last clause, PLAN
6.1's statement, PLAN 13's disclosure) there were more such. To keep nine claims, the lead claim and its
rule's note are one claim (the first build's `p.c1` and `p.c2`), and so are the failure mode and the scope
(its `p.c5` and `p.c6`).

| key | colour | text |
|---|---|---|
| `p.c1` | ink | Object, the lead result: foresight failed in 8.3% of 1000 runs, the best of five brake rules in 12.9% (brake-ttc-hand, chosen after the run, exact two-sided McNemar test on the same seeds, p = 3.5e-09), a rule that braked at -5 m/s² or harder for 72% of the benign pedestrians |
| `p.c2` | ink | Child: foresight 14.8%, the same rule 16.4%, p = 0.048, not adjusted for testing two classes, child and object |
| `p.c3` | ink | Post hoc, not part of the verdict: against the quiet brake rule, child 14.8% against 16.6% (p = 0.013), object 8.3% against 13.7% (p = 2.7e-12) |
| `p.c4` | ink | Foresight's main failure mode: a child first seen just outside the corridor, 130 of its 148 child failures. Scope: child and object only, no slip or gust reflex |
| `p.c5` | ink | for a recording of the C build on the host: Every rate here comes from RESULTS-3: the Python reference on the host. The C build recorded here was shown to be the same design (the same outcome in each of 301 scenarios for all four vehicles; in kill 3050010 its commands differ from the reference's after the kill: a killed AI cannot deliver a cycle begun in the kill's tick), not re-measured |
| `p.c6` | ink | "The AI is slow" is configured: the network itself is small, and its 100 ms latency stands for a large model, while the imagination's work per cycle is real |
| `p.c7` | ink | This scene is one example: 21 of 1000 child runs end like this (the scene's `head.common`) |
| `p.c8` | ink | scene 4 only, PLAN 4.2 verbatim: 150 ms after the AI's last command, foresight's loop starts a controlled stop and stops using the reflex; until the last reflex expires, 1.0 s after its observation, its street thresholds still detect hazards, and a hazard in the path gets full braking. |
| `p.c9` | muted | scene 4 only: In this scene the four AIs are killed at 1.052 s, restart at 1.508 s and command again at 1.706 s, and the child is first sensed at 1.709 s, after they command again (`"%.3f s"` of the kill time, the restart time, the first command's adoption and the earliest `hazard.seen`; "before they command again" or "before they are killed" when it is so) |

Sources: `p.c1` RESULTS-3's "Lead claim" (line 240) and PLAN.md's "Decided by the user" (its last clause,
which the first build left out); `p.c2` RESULTS-3 lines 3-8 and "Wording for public claims"; `p.c3` the
post-hoc table (lines 173-174); `p.c4` line 329, line 424 and "Scope"; `p.c5` PLAN 6.1 and PLAN 10's
statement, for the C build (E2: 1,204 of 1,204, the run whose identity the scene line's `e2` carries, 3.2), and
the clause on kill 3050010 PLAN decision 22 (seed 3050010 is reported with decision 19's explanation wherever
equivalence is reported), in the README's words cut to fit `p.c5`'s two lines (the commands differ from the
reference's after the kill, PLAN 6.4; the outcome is the same for the four vehicles; to make
room, "held-out" before "scenarios" was dropped; measured: two lines, the longer 1626.8 px of the 1640, and
scene 4's last claim line still at y 957);
`p.c6` PLAN 13, risk 10. The
times of `p.c9` use three decimals because the first command (1.706 s) and the first sensing (1.709 s) are
3 ms apart.

### 5.4 Foot

- `p.foot.names` (150, 1020, tag, muted): "in RESULTS-3: AI alone is normal, the quiet brake rule
  brake-lane, the jumpy brake rule brake-ttc-hand".
- `p.foot.left` (150, 1060, tag, muted): "ooc: hazards never imagined, a pedestrian from the left, an
  animal, a runner".
- `p.foot.right` (1790, 1060, tag, end, muted): "simulated time, simulated vehicles and sensors".

---

## 6. Tests

Both test programs keep Trimaran's output and exit codes: each check prints `  ok:   ...` or
`  FAIL: ...: <what was found>`, then `<name>: N passed, M failed` and PASS or FAIL; exit 0 on pass, 1 on
any failure, 2 on CANNOT RUN (no browser, no stream, a missing tool). The stream test also prints
`  info: ...` lines, which count neither way: S5's distances in ulp (6.1). The exit status 3 that the stream
test had while Q-B1 was open (a run whose only failures were the strict S5 check's rounding differences) is
gone with the user's decision on Q-B1 (PLAN decision 34), since nothing is left failing for it. No check is
ever loosened or skipped to make a run pass, and no silent retry is added (where PLAN.md is absent, as in the
public copy, the stream test's three checks against it are not made, and an info line says so): Trimaran's one unexplained "page wrote no dump"
is the kind of failure that is recorded and investigated.

### 6.1 The stream test (builder 1): `tests/host/test_scene_stream.py <stream>`

Python standard library only, run with `-B -I`. The truth it compares with is never the stream itself:

| # | check | truth |
|---|---|---|
| S1 | every line is valid UTF-8 and one JSON object starting with `{`; only scene, frame and event lines; `²` appears as itself | the format (3.1) |
| S2 | five scene lines, scenes 1 to 5 in order, `of` 5, seeds, classes, titles, hazard words, how-common lines and all fixed labels exactly as in 2.4-2.7, 4.1 | this file's tables, encoded in the test |
| S3 | frames: one at every tick multiple of 5 from 0 to `show_end` and at every event tick up to it; `n` from 1 consecutive; ticks non-decreasing; exactly one end frame, at `show_end`; `show_end` obeys its rule | 3.2, 3.3 |
| S4 | events: ticks in order; every type of 3.4 that the run implies is present (`hazard.seen`, `react`, `steer.first`, `brake.first`, `end` for each vehicle; `ai.killed`, `ai.restart`, `ai.first`, `stop.start` in scene 4; `hard.start` for the jumpy rule in scenes 2 and 3; `slow.*`, `show.end`) | the reference's record |
| S5 | each `end` event: `end`, `t_end_hex`, `hard_ms`, `brake3_ms`, `trig_hex` equal the line of `tests/data/reference-equiv.txt` for that seed and vehicle, character for character; `impact_hex` and `v_end_hex` are hexadecimal floats; and the outcome is the reference's as PLAN 6.4 defines it, which decides (the same end, the same tick, the impact within 0.01 m/s; PLAN decision 34, Q-B1). How far `impact_hex` and `v_end_hex` are from the reference's, in ulp, is printed as information (`info:`), not checked: the C build differs from Python by 1 to 429 ulp in 13 of the 20 runs. Until decision 34 they had to be equal character for character | `reference-equiv.txt` (the Python reference), PLAN 6.4 |
| S6 | each `end` event's `react_ms`, `react_brake_ms`, `react_steer_ms`, `t_hz_tick`, `min_clear_mm` equal `round(x * 1000)` of the record in `v2-final.jsonl.gz` | `v2-final.jsonl.gz` |
| S7 | the end frame's words and details, rebuilt in Python from the reference's values with the formats of 3.5 (e.g. `"at %.0f km/h" % (impact * 3.6)`), equal the stream's; they also equal 4.4's tables | `reference-equiv.txt`, `v2-final.jsonl.gz`, 4.4 |
| S8 | the rates: recomputed from `v2-final.jsonl.gz` (`"%.1f%%" % (100 * n / 1000)`) equal the labels, and each string appears in RESULTS-3 at the lines cited (4.3, 5.2); the how-common lines (PLAN decision 38): each scene's pattern worked out from its own record by 4.1 (the four outcome words of 3.5, what a HIT hit, and what else the line claims), its words those of the stream's end frame, and recounted over the class: 21, 262 of 382, 21, 10 of 359, 22, each scene's seed the lowest; and 130 of 148 from RESULTS-3 line 329 | `v2-final.jsonl.gz`, RESULTS-3, the stream's end frame |
| S9 | `cmd.adopt` ticks identical for the four vehicles in every scene, every 100 ticks while the AI runs, and exactly the release ticks of the AI's cycles from the scenario's `phase` by `src/common/fs_sched.h`'s rule, less those the kill loses, up to the last run's end (scene 4: the last before the kill at 1006, the first after the restart at 1706, 4.4); `top.due` and `nums.ai_bar` follow them: the next `cmd.adopt`, or one cycle after the last when a kill or the end of every run comes first; the AI's state words follow `ai.killed`, `ai.restart`, `ai.first` | 3.5, 3.6, the scenario, 4.4 |
| S10 | the stats texts at the end frame equal 4.4's tables (reaction times and sources) | the re-run of the reference (4.4) |
| S11 | `fs_scene`'s digest of each of the 20 runs equals `fs_equiv`'s digest for that seed and vehicle (`build/equiv-host.txt`) | E2 |
| S12 | no field named `ms` other than the reaction events' (`react`, `steer.first`, `brake.first`: ticks since that vehicle's `hazard.seen`, simulated time, 3.1), and no text matching a wall-clock or host-timing pattern (the one phrase "not re-measured", PLAN 6.1's, is taken out before the search); panel texts as in section 5; `p.c1` carries RESULTS-3's lead claim with its numbers and last clause; `p.c6` and `top.note` are what PLAN 13 (risk 10) says the demo discloses, and `top.note` is a label of six words or fewer, with no full stop or semicolon, that names the AI's latency, 100 ms, as configured (PLAN decision 36); `p.c5`: the scene lines' `build` and `e2` (3.2): the same in all five, `e2.id` equal to `build`, E2 on the scenario and reference files the test reads (301 scenarios), the same outcome in all 1,204 runs; `p.c5` names kill 3050010, that its commands differ from the reference's after the kill, and decision 19's reason, and `foot.right` names kill 3050010 and points to the panel (PLAN decision 22); `e2`'s expected runs and status are 1,204 and pass; `p.c9`'s first sensing from `v2-final.jsonl.gz`; for a recording on QNX (3.9), `foot.right` and `p.c5` in F-Q1's wording, all five scene lines recorded on QNX with the same `e3` and `target_sha256`, `e3.id` equal to `build`, `e3.target_sha256` the programs recorded with, E3 1,204 and E4 1,204 of 1,204 runs, status pass, and E4's baseline E2's lines (`e3.baseline_sha256` = `e2.lines_sha256`); QNX is named only as where a recording was made and, in F-Q1's two texts, as its build | 1.3, 3.2, 3.9, 5, PLAN decisions 19, 22, 36 and 37 |
| S13 | the numbers that place things in the picture, in every frame: the frame at tick 0 shows the scenario's initial state (f, yf, psi, v); from frame to frame the front moves as its speed says (trapezoid, 2 mm and 2%) and yf, psi and v change no faster than a car can; the hazard where the scenario puts it and `Obj.update` moves it from its trigger (1 mm), with its state; `hazard.move` and `hazard.appear` exactly when it starts to move or appears (the trigger by the front checked against the frames' f); the oncoming car where the scenario puts and moves it; and each running `"%.0f km/h"` is the frame's own v | `tests/data/scenarios-equiv.txt`, `world.c`'s object and oncoming car (re-done in Python), the vehicle's own motion |

Plus `tests/host/test_feed.c` (3.7) in `make host-test`, and a host test that a counting observer (an
`fs_run_observe` callback that only counts) gives the same `out->digest` as no observer.

### 6.2 The viewer test (builder 2): `tests/host/test_viewer.py <stream>`, `scripts/viewer_test.sh`

Method (Trimaran's): for each scene, `viewer/headless.py dump <stream> <scene> <at>` at `at=end`,
`at=panel`, and each special frame, and `at=all` (every frame); the page reports `drawn` (key to text,
before any wrap: what it meant to draw, which no check compares), `layout` read back from the DOM (each
text's key, the text it shows, its region, its boxes in sheet units and in its own units, font size,
weight, colour, opacity and visibility, whether it is topmost, its status block; the regions; the
`data-obst` lines; every `data-g` shape) and `resources`. `headless.py live <stream> <scene>` runs the page
in real time for V12.

Special frames, found by scanning the stream's events (the frame whose `tick` is the event's): the
scene's first `hazard.seen`; each vehicle's `react`, `steer.first`, `brake.first`, `hard.start`,
`stop.start` and `end`; `ai.killed`, `ai.restart`, `ai.first`; each Foresight `mode` change; `slow.start`
and `slow.end`; the frame 120 ticks after the first `hazard.seen` (the reference's running frame); the
end frame. For each, also once with `speed=4`.

| # | check |
|---|---|
| V1 | **every text against the stream**: the set of drawn text keys equals the set expected for that frame (the scene labels of 2.4-2.7 that the sheet draws, the frame's `texts`, the tick labels of its `veh[i].ticks` (the `seen` label in row 0 only), `top.speed` unless it is the end frame; on the panel, the scene's `panel` keys and `p.file`), and each text **the DOM shows** (its lines joined by a space) equals the stream's character for character. The page's own `drawn` record is never the truth: the first test compared it, and a page showing other numbers than it recorded passed (the review's finding) |
| V2 | every text in `layout.texts` has a non-empty key; no drawn key without an expectation; no expected key not drawn |
| V3 | `top.speed` equals `labels["speed.20"]` when the frame's `slow` is 1 (and the chosen speed is faster), otherwise the chosen speed's label; absent on the end frame |
| V4 | the picture follows the frame: the shapes in the DOM (2.8) where the frame's numbers put them by 2.3, 2.5 and 2.6, computed by the test: each car's body at its f and yf, turned by its psi, outlined red exactly when hit, brake lights exactly when braking; the hazard at its x and y in its state's form (none, standing, moving with its arrow, hit in red with its ring); the ticks; the oncoming car; the AI's bar (dashed when out, filled to `ai_bar`); the gap mark; the parked cars (the scene's `parked`) and the road furniture; every shape fully shown and untransformed by CSS. Also, on the special frames and in V13 on every frame: each row's vehicles, hazards, parked and oncoming cars clipped by one rect, its road window (2.3); each row drawn in 2.6's order (the road and its lines, then what the strip shows, then its labels); nothing painted over a shape of the strip (at the middle of its box, or a ring's right end) but a shape of the strip drawn after it in its row or a text, nor over the road strip and its lines (at each of their probe points, 2.8, which the dump's must equal: 149 a row) but what 2.6 draws after them (the lines over the strip, what the strip shows in the row, a text); each gap label at the middle of its mark's end bars |
| V5 | layout, over all texts of the frame: font size >= 18 **as rendered** (the attribute's size times the text's scale on the sheet, its box on the sheet against its box in its own units, which must be 1; no CSS transform on a text); every text fully shown (opacity 1 up to the document, visible, displayed); nothing painted over a text (it is the topmost element at the middle of each of its lines); each text inside its region (1 px); no two texts overlap (1 px; a status block counts as part of its text); x within 40..1790 and y within 0..1080 (1 px); no label crosses a `data-obst` tick line (0 px) |
| V6 | no outside resource: `index.html` has no `http:`, `https:`, `ws:` or `ftp:` anywhere but the SVG namespace's name, no protocol-relative string, no `<link>`, `<img>`, `<script src>`, `@import` or `@font-face`, no `new Image`, `Worker`, `.src =` or `src`/`href` attribute set at run time, `fetch` only of `/info` and `/stream`; every entry of `resources` is this server's `/info` or `/stream` (or the browser's own `/favicon.ico`), in the dumps and in real playback (V12) |
| V7 | `p.file` equals "replay of " + the stream's file name |
| V9 | the colour of each text from its attr; a status block where gen5's `result()` puts it, as wide as 2.6 says, around its whole word, fully painted |
| V11 | the pacing through the page's `play=` hook (its playback clock in 16 ms steps), and at each point played the texts the DOM shows are that frame's or that panel's |
| V12 | **real playback**: `headless.py live` loads the page as a viewer does and reads it through the DevTools protocol while it runs on its own `requestAnimationFrame` loop: each reading shows the frame its clock has reached, with the stream's texts; the clock runs at the speed in effect (1, 1/4 and 1/20 chosen with `S`, and 1/20 by itself in the slow window; DESIGN 2.10's rule worked out by the test, within 12% and 60 ms); Space, Right, Left, H, PageDown, PageUp and Home do what 2.10 says; nothing is loaded but `/info` and `/stream` |
| V13 | **every frame** of every scene, drawn in one page (`at=all`) and read back from the DOM: its texts as V1 and its picture as V4, with V4's clip, drawing-order, topmost and gap-label checks (the special frames are 10 to 20 of 745 to 1307 a scene; the first test drew only those, and until review C1 part 3's VT-2 was finished it checked the clip, the order and what is topmost on those only) |
| V14 | **STOPPED's gap mark**, which no recorded scene shows (no vehicle of the five stands still, 4.4): a copy of the stream under test in which one real running frame is given STOPPED's fields: of the first object scene, the frame where 3.5's distance (from the vehicle's box to the hazard's circle, worked out from the frame's numbers, the scenario's radius in `tests/data/scenarios-equiv.txt` and the box in `src/common/fs_const.h`) is the smallest, at least 0.1 m, in a row whose hazard is drawn, not hit, and whose mark (the front plus that distance) ends at or before the hazard's near edge; each such row gets the word, "%.1f m short", the gap label and `gap`. It is a running frame, not one where the vehicle stands: the mark and its label where a stop there would put them, among the frame's real texts and shapes. The copy must be the stream line for line but that frame's, and that frame the stream's with only those fields changed, each as 3.5 and 2.6 give it from the stream's own line (so the case cannot drift from the page's real input); the page draws it and every check of a special frame passes, the gap mark and the gap label's place among them |

V8 (place, class, size, weight) and V10 (the end frame drawn alone) are as builder 2 wrote them. CANNOT RUN
(exit 2) when there is no browser or `headless.py` exits 2. `scripts/viewer_test.sh` with no
argument tests the newest stream (`viewer/newest.py`), prints everything but the `ok:` lines and exits
0/1/2; a run for the record is kept as `reports/scenes/viewer-test-<YYYYMMDD>-<commit>.txt`. Screenshots
(`headless.py shot`) go to `viewer/screenshots/<stream stem>-scene<n>-last.png`, `-panel.png`,
`-running.png` (120 ticks after seen) and, for scene 4, `-killed.png` and `-restarting.png`.

### 6.3 The equivalence guard (builder 1, for any change to code shared with the closed loop)

Before the first change to `src/sim/run.c` or anything else `fs_equiv` links: `make build/host/fs_equiv`,
`scripts/equiv_host.sh`, and keep the result as `build/equiv-host-before.txt`. After the change: rebuild,
run again, and require **1,204 of 1,204** and `diff build/equiv-host-before.txt build/equiv-host.txt`
empty (each line carries its run's digest). Never change an expression of the loop: the observer gets
state through new locals and a call that is skipped when the callback is NULL.

---

## 7. Who owns what

Two builders work in parallel. Neither edits the other's files; questions go to the notes file.

**Builder 1, the stream.**
- `src/`: `src/sim/run.c` gains `fs_run_observe(scn, vehicle, out, us, modes, fn, ctx)` with
  `fs_run_modes` as its wrapper (fn = NULL), calling `fn` once per tick after the command is computed and
  before the world's step, and once after the loop with the final world (a `struct fs_tick_view`: tick,
  time, world, measurement, hold, rule or NULL, loop or NULL, mode, the applied command, the AI's dead
  flag, the releases adopted this tick, the next release). No computed bit changes (6.3).
- `src/sim/feed.c`, `feed.h` (3.7); `src/sim/scene_text.h` (every static text of sections 2, 4 and 5,
  copied from this file); `src/sim/scene_main.c` building `build/host/fs_scene`.
- The `Makefile`, for both builders:
  - `$(H)/fs_scene` and `$(H)/test_feed` (the latter in `host-test`);
  - `scenes`: build `fs_scene`, run `scripts/record_scenes.sh`, then the stream test;
  - `scene-test`: `python3 -B -I tests/host/test_scene_stream.py $(STREAM)`;
  - `VIEW_PORT ?= 8643` and `view-replay`: `python3 viewer/serve.py replay $(STREAM) --port $(VIEW_PORT)`;
  - `viewer-test`: `./scripts/viewer_test.sh $(STREAM)`;
  - `STREAM` empty by default: the scripts then pick the newest stream.
- `tests/host/test_feed.c`, `tests/host/test_scene_stream.py`, `scripts/record_scenes.sh`,
  `reports/scenes/` (streams and transcripts), the `.gitignore` line for `reports/scenes/*-wip.*`.

**Builder 2, the viewer.**
- `viewer/index.html` (sections 1, 2, 5), `viewer/serve.py` (replay only, 127.0.0.1, port 8643,
  endpoints `/`, `/index.html`, `/info` = `{"mode": "REPLAY", "file": <name>, "done": true}`,
  `/stream?from=N`; `.jsonl` or `.jsonl.gz`; standard library only, no request log, `Cache-Control:
  no-store`), `viewer/newest.py`, `viewer/headless.py` (`dump <stream> <scene> <at> [<speed>]`, `shot
  <stream> <scene> <at> <png>`), `tests/host/test_viewer.py`, `scripts/viewer_test.sh`,
  `viewer/screenshots/`.
- Builder 2 does not edit the Makefile; builder 1 adds its targets.
- Until builder 1's streams exist, builder 2 works from `viewer/sample-stream.jsonl` (hand-made, a test
  fixture with made-up values; scene 1 and a short scene 4 for the AI's states). It has the three line
  types and every frame field, but not every key of section 3: no `build` or `e2` on its scene lines (nor a
  QNX recording's `e3` and `target_sha256`), no `top.note` label, no `veh` field `gap`, and none of the
  events `hazard.appear`, `hazard.move`, `hard.start`, `hard.end`, `rule.trigger`, `rule.release`,
  `reflex.adopt` and `reflex.expired`.

**Shared, read only for both:** this file, `PLAN.md`, `feasibility/` (frozen), `tests/data/`.

**Headless browser, under the rule that nothing outside the worktree's `build/` is deleted.** `headless.py`
takes the first browser it finds: `chromium`, `chromium-browser` or `google-chrome` on the PATH; else, on the
Windows side, Chrome (`/mnt/c/Program Files/Google/Chrome/Application/chrome.exe`, then the same under
`Program Files (x86)`), then Edge (`/mnt/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe`, then
the same under `Program Files`); with none it exits 2 (CANNOT RUN). Ubuntu-24.04 has none of the three on
the PATH, so here it is Windows Chrome. It starts `serve.py replay` on a free port of 127.0.0.1 and opens the
page on `localhost` (`.wslconfig` has `networkingMode=mirrored`, so a Windows browser reaches it; `live`
reaches the browser's DevTools port on 127.0.0.1 the same way). The profile is the worktree's
`build/viewer-profile/`, passed to a Windows browser as its `wslpath -w` UNC path
(`\\wsl.localhost\Ubuntu-24.04\...`) and to a Linux browser as it is. `headless.py` creates it when it is
missing and never deletes it; inside it, it removes only its own `DevToolsActivePort` (before `live`) and
`shot.png` (before `shot`, which has the browser write the picture there and then copies it out). Deleting
and recreating the folder is allowed (it is under `build/`). One run at a time: an exclusive `flock` on
`build/viewer-profile.lock`.

History. Trimaran made a temporary profile in a Windows public folder and
deleted it; that deletion is not allowed here. This file first chose the profile under `build/` on the WSL
share, untested then, with a fallback in case Chrome refused a profile there:
one fixed profile in a Windows public folder, created once, reused, never deleted by our
scripts. Chrome took the profile on the share (lane B's notes, B16; it prints harmless crashpad `LockFileEx`
errors on stderr), so the fallback was never made and `headless.py` has none.
Never touch Trimaran's leftover profile folders. Never run Trimaran's scripts
in place (they would write `__pycache__` into its repository): copy them, and run Python with `-B`.

---

## 8. Assumptions and open questions

Recorded in lane B's notes (not published; same numbering), with a recommendation for each;
the user decides. The user's answers of 1 December (PLAN decisions 34, 36 and 37) are marked at each item
below. In short, this file assumes:

- A1. Trimaran's rules come from its working repository's viewer design (read only, not published); its
  public repository has none. They are copied as rules, not as its briefs' text.
- A2. Where the frames and Trimaran's rules conflict, the frames win (1.2).
- A3. The result word for a vehicle that steered past the hazard is AVOIDED (green), with "0.6 m clear";
  the frames had no word for it, and STOPPED never happens in these scenes. Confirmed (Q2 to Q4, decision 36).
- A4. The stats show "reacted", "steered by" and "braked by" (three slots, 2.6, 3.5): with the frames'
  two lines, Foresight's reflex steering, its main action in four scenes, would not appear at all.
  Confirmed (decision 36).
- A5. "Seen" is each vehicle's own `t_hz`; the top line uses the earliest of the four.
- A6. Scene 2's "hard braking" shows the demand (-10.0 m/s²), the quantity the phantom criterion is on;
  the detail says "braked 177 ms for no one". Confirmed (decision 36).
- A7. The footer is corrected to RESULTS-3's definition (2.7). Confirmed (decision 36), and the frames'
  footer in `viewer/reference/gen5.py` corrected to the same words; the PNGs were not drawn again (2.7).
- A8. The end frame is at `show_end`, when every car has ended or left the window (3.3). Confirmed
  (decision 36).
- A9. The window is the hazard ± (40 m before, 10 m after); the axis reads 0 to 50 m from the window's
  origin; vertical scale 12 px/m (2.3); the oncoming car is drawn. Confirmed (decision 36).
- A10. BRAKING (and the brake lights) means an applied demand of -1 m/s² or less.
- A11. Speeds 1, 1/4, 1/20 as PLAN 7.4, not the frames' 1/10; the slow windows of 4.2.
- A12. The AI's state is shown in the frames' "next AI command" slot, one for all four (2.5).
- A13. Scene 5's second caption stands in Foresight's row under its result; the frame header has room for
  three lines only.
- A14. "replay of <file>" is on the honesty panel only.
- A15. Titles of scenes 3 to 5 are new, in the frames' voice (4.1).
- A16. The panel is shown for 30 s (first 12 s) after each scene's end frame, which is held 4 s.
- A17. The jumpy rule keeps its note "adds a time-to-collision rule", though both rules are
  time-to-collision rules in the lane frame (the jumpy one also predicts lateral motion).
- A18. PLAN 7.2's "each labelled example" is carried by the panel's "This scene is one example: ..."
  (`p.c7`); the sheet keeps the frames' "held-out test, a simulation".
- A19. PLAN 4.2's sentence on the AI's death is on scene 4's honesty panel, verbatim (`p.c8`); the sheet
  shows states only.
- A20. The headless browser's profile: under the worktree's `build/` first, else one fixed reused folder
  (section 7). Superseded: the profile under `build/` worked, and `headless.py` has no fallback.

Added by the fixer after the adversarial review (30 November; recorded in the notes file):

- A21. PLAN 6.1's two statements on the sheet are `top.rates` ("held-out test in Python, % of 1000 runs")
  and `foot.right` ("this C build: shown to be the same design, not re-measured"), and on the panel `p.c5`,
  PLAN 10's statement with "the C build recorded here" for "the QNX build" (1.3, 2.5, 2.7, 5.3). They follow
  the recording's source; a QNX recording has F-Q1's wording, approved (PLAN decision 36; 1.3).
- A22. PLAN 13's disclosure that the AI's slowness is configured is `top.note` under the AI's bar, in the
  frames' empty band at y 198, and `p.c6` on the panel in PLAN 13's own words (2.5, 5.3). The user kept it on
  the sheet, cut to six words or fewer, "labels, not sentences" (F-Q3, decision 36): it is now "configured
  AI latency: 100 ms" (five words), which keeps what PLAN 13 has the demo disclose, that the 100 ms latency
  is configured; the panel's sentence adds that it stands for a large model. It was "the AI's 100 ms latency
  is configured, standing for a large model" (12 words).
- A23. To keep nine claim slots, the lead claim and its rule's note are one claim, and the failure mode and
  the scope are one (5.3).
- A24. "next AI command in N ms" counts to the running AI's next command as its scheduler holds it; before
  the kill that is the command the kill loses, not the first after the restart (3.5).
- A25. STOPPED's "m short" and its gap mark measure from the vehicle's box to the hazard's edge (3.5, 2.6).
- A26. The status blocks are gen5's width (2.6).

Questions added by the fixer (notes file): F-Q1 the wording of `foot.right` and `p.c5` for a recording on
QNX, which can only claim equivalence once E3 shows it: **decided (36)**, approved as recommended ("this
QNX build: shown to be the same design, not re-measured", with the 3050010 clause, once E3 has passed on
it; 1.3), built with Q5 (3.9); F-Q2 PLAN 4.2 and decision 19 said "the final run's 1,000 kill scenarios", but the final run
(RESULTS-3, `v2-final.jsonl.gz`) had 600, and one of the six seeds listed, 3050657, is not among them:
**settled** by the review's correction (`f531fdb`), both now say "5 of the final run's 600";
F-Q3 whether `top.note` should stay on the sheet or move to the panel only: **decided (36)**, kept on the
sheet, six words or fewer, labels, not sentences (A22, 2.5).

Questions for the user, batched in the notes file with a recommendation each: Q1 scene 4's child is first
sensed 3 ms after the AIs are back (five other seeds of the pattern have it sensed during the outage):
**decided (36)**, scene 4 keeps 3050013; Q2 to Q4 confirm A3, A4, A6 to A9: **decided (36)**, confirmed;
Q5 on QNX the stream needs world truth that PLAN 2.2's objects do not carry (pose, speed, hazards,
`t_zone`, the end) and Foresight's mode: a truth object written by `fs_sim` and read only by `fs_rec`, or
`fs_sim` writing the world part of the stream: **decided (37)**: the truth object, written by `fs_sim` and
read only by `fs_rec`, and the five scenes recorded on QNX in step mode, each recording checked bit for bit
against the host build. Status: done. S8 checks on the target who may open the truth object (5.3 of
PLAN.md); the five scenes were recorded on QNX at `4c08041`, the final code (`reports/scenes/qnx-20261202-4c08041.jsonl.gz`):
20 of 20 runs bit for bit the host build's, each scene's stream the host build's byte for byte apart from the
four texts that say where it was recorded; on it the stream test passes (1,045 checks, 0 failed,
`reports/scenes/scene-test-20261202-4c08041-qnx.txt`) and the viewer test (10,152 checks, 0 failed,
`reports/scenes/viewer-test-20261202-4c08041.txt`). Numbers in texts with a fixed count of decimals are made
by `feed_fixed` (3.7, PLAN decisions 42 and 50).

The builder's B2, the tick labels' halo (a road-coloured stroke behind the "brake", "stop" and gap labels
on the strip, `index.html`'s `o.halo`, so that the oncoming car passing under them in scene 1 does not cut
through the glyphs): **decided (36)**, kept.

Q-B1, the stream test's strict S5 check of `impact_hex` and `v_end_hex` (the C build differs from Python by
1 to 429 ulp in 13 of the 20 runs): **decided (34)**: PLAN 6.4's definition decides, and the distances in
ulp are printed as information (6, 6.1).
