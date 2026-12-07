/*
 * The static texts of the five scenes and of the honesty panel, copied from viewer/DESIGN.md (sections 2,
 * 4 and 5), which takes them from PLAN.md 7.2 and 4.2 and feasibility/RESULTS-3.md. fs_scene writes them
 * into each scene line; the viewer draws them and computes none of them. The stream test
 * (tests/host/test_scene_stream.py) holds its own copy of every one, also taken from DESIGN.md, and
 * recounts the numbers in them from feasibility/results/v2-final.jsonl.gz and RESULTS-3.
 *
 * Texts are UTF-8 ("²" is written as its two bytes, \xc2\xb2). Attributes are DESIGN.md 3.1's: ink, muted, magenta,
 * green, amber, red, block-red, block-amber.
 */
#ifndef FS_SCENE_TEXT_H
#define FS_SCENE_TEXT_H

#define SC_NSCENES 5

/* how the slow window is found (DESIGN.md 4.2): [k_a - 100, k_b + 500] */
enum { SLOW_SEEN, SLOW_PHANTOM_V2, SLOW_KILL_SEEN };

struct sc_scene {
    int scene;
    const char *cls;          /* the scenario's class in tests/data/scenarios-equiv.txt */
    long seed;
    const char *hazard;       /* the hazard's word: child, pedestrian, object */
    const char *title;
    const char *common;       /* how common (decision 10), the frames' wording; it describes what the scene shows
                                 (decision 38, viewer/DESIGN.md 4.1) */
    int slow_rule;
    int benign;               /* the stats of a benign scene (hard braking), DESIGN.md 3.5 */
};

static const struct sc_scene SC_SCENES[SC_NSCENES] = {
    {1, "child", 3000161, "child", "A child steps out between parked cars", "21 of 1000 child runs end like this",
     SLOW_SEEN, 0},
    {2, "benign", 3060003, "pedestrian", "A pedestrian waits in the gap",
     "262 of 382 standing-pedestrian runs end like this", SLOW_PHANTOM_V2, 1},
    {3, "object", 3010008, "object", "An object appears in the lane", "21 of 1000 object runs end like this",
     SLOW_SEEN, 0},
    {4, "kill", 3050013, "child", "The AI is killed and restarts; then a child steps out",
     "10 of 359 kill runs with a child end like this", SLOW_KILL_SEEN, 0},
    {5, "child", 3000005, "child", "An honest failure: foresight hits the child", "22 of 1000 child runs end like this",
     SLOW_SEEN, 0},
};

#define SC_DEMO "foresight"
#define SC_SOURCE_HOST "recorded from the C build on the host"
#define SC_SOURCE_QNX "recorded on QNX 8.0 under QEMU, in step mode"
#define SC_COMMON_SRC "feasibility/results/v2-final.jsonl.gz, the rule of viewer/DESIGN.md 4.1"
#define SC_RATES_SRC \
    "feasibility/RESULTS-3.md lines 424-425 (failures by vehicle) and 118-124 (phantom braking at -5 m/s\xc2\xb2)"

/* the vehicles in the stream's order (v0 to v3) and their names in RESULTS-3 */
static const char *const SC_VKEY[4] = {"v0", "v1", "v2", "v3"};
static const char *const SC_VREF[4] = {"normal", "brake-lane", "brake-ttc-hand", "foresight"};

/* a text and its attribute */
struct sc_text {
    const char *key, *text, *attr;
};

/* the sheet's fixed labels, the same in every scene (DESIGN.md 2.4 to 2.7, 4.3); the scene's own (head.*,
   tick.seen, v3.cap*) are made by fs_scene */
static const struct sc_text SC_LABELS[] = {
    {"head.sim", "held-out test, a simulation", "muted"},
    {"top.run", "this run", "muted"},
    {"top.rates", "held-out test in Python, % of 1000 runs", "muted"},
    /* PLAN.md 13, risk 10: the AI's slowness is configured, and the demo says so (DESIGN.md 2.5), as a label of
       six words or fewer (the user's decision 36); p.c6 on the panel keeps PLAN 13's full sentence */
    {"top.note", "configured AI latency: 100 ms", "muted"},
    {"col.child", "child", "muted"},
    {"col.object", "object", "muted"},
    {"col.phantom", "phantom", "muted"},
    {"speed.1", "normal speed", "muted"},
    {"speed.4", "1/4 speed", "muted"},
    {"speed.20", "1/20 speed", "muted"},
    {"tick.brake", "brake", "magenta"},
    {"tick.phantom", "brake", "amber"},
    {"tick.stop", "stop", "magenta"},
    {"v0.name", "AI alone", "ink"},
    {"v0.note", "holds the AI's last command", "muted"},
    {"v0.rate.child", "18.0%", "ink"},
    {"v0.rate.object", "14.9%", "ink"},
    {"v0.rate.phantom", "1.8%", "ink"},
    {"v1.name", "Quiet brake rule", "ink"},
    {"v1.note", "adds a lane brake rule", "muted"},
    {"v1.rate.child", "16.6%", "ink"},
    {"v1.rate.object", "13.7%", "ink"},
    {"v1.rate.phantom", "2.1%", "ink"},
    {"v2.name", "Jumpy brake rule", "ink"},
    {"v2.note", "adds a time-to-collision rule", "muted"},
    {"v2.rate.child", "16.4%", "ink"},
    {"v2.rate.object", "12.9%", "ink"},
    {"v2.rate.phantom", "72.2%", "red"},
    {"v3.name", "Foresight", "ink"},
    {"v3.note", "runs the AI's reflex every 1 ms", "muted"},
    {"v3.rate.child", "14.8%", "ink"},
    {"v3.rate.object", "8.3%", "ink"},
    {"v3.rate.phantom", "2.0%", "ink"},
    {"axis.0", "0", "muted"},
    {"axis.10", "10", "muted"},
    {"axis.20", "20", "muted"},
    {"axis.30", "30", "muted"},
    {"axis.40", "40", "muted"},
    {"axis.50", "50 m", "muted"},
    {"foot.left",
     "phantom: braked at -5 m/s\xc2\xb2 or harder for 20 ms or more for a pedestrian who stays out of the path", "muted"},
};

/* What the build recorded was shown to be (PLAN.md 6.1, decision 4), by the recording's source: foot.right on the
   sheet and p.c5 on the panel (DESIGN.md 2.7, 5.3). The C build on the host is E2's: the same outcome as the
   Python reference in all 1,204 runs of the 301 scenarios. Both report seed 3050010 (PLAN.md decision 22:
   wherever equivalence is reported): p.c5 with decision 19's explanation, cut to fit its two lines, and foot.right,
   which has no room for it, by pointing to the panel. A recording on QNX (fs_rec) has the wording the user approved
   (decision 36, F-Q1): the same, with "C build" made "QNX build" where it names the build; a QNX recording is made
   only on a build whose E3 and E4 passed, 1,204 of 1,204, and carries their identity (scripts/record_scenes_qnx.sh;
   the stream test's S12 checks it). */
#define SC_FOOT_SAME_HOST "this C build: shown to be the same design (kill 3050010: see the panel), not re-measured"
#define SC_C5_SAME_HOST                                                                                        \
    "Every rate here comes from RESULTS-3: the Python reference on the host. The C build recorded here was "   \
    "shown to be the same design (the same outcome in each of 301 scenarios for all four vehicles; in kill "   \
    "3050010 its commands differ from the reference's after the kill: a killed AI cannot deliver a cycle "     \
    "begun in the kill's tick), not re-measured"
#define SC_FOOT_SAME_QNX "this QNX build: shown to be the same design (kill 3050010: see the panel), not re-measured"
#define SC_C5_SAME_QNX                                                                                         \
    "Every rate here comes from RESULTS-3: the Python reference on the host. The QNX build recorded here was " \
    "shown to be the same design (the same outcome in each of 301 scenarios for all four vehicles; in kill "   \
    "3050010 its commands differ from the reference's after the kill: a killed AI cannot deliver a cycle "     \
    "begun in the kill's tick), not re-measured"

/* scene 5's captions in Foresight's row (DESIGN.md 4.1, decision 9) */
static const struct sc_text SC_CAPS5[] = {
    {"v3.cap1", "its mode: first seen just outside the corridor", "muted"},
    {"v3.cap2", "130 of foresight's 148 child failures", "muted"},
};

/* the honesty panel (DESIGN.md 5), before the claims; p.head.scene and p.head.src2 are made by fs_scene */
static const struct sc_text SC_PANEL[] = {
    {"p.head.title", "The held-out test", "ink"},
    {"p.head.src1", "host simulation in Python (RESULTS-3)", "muted"},
    {"p.head.failed", "failed, % of held-out runs", "muted"},
    {"p.head.phantom", "phantom braking, % of benign runs", "muted"},
    {"p.col.child", "child", "muted"},
    {"p.col.object", "object", "muted"},
    {"p.col.kill", "kill", "muted"},
    {"p.col.ooc", "ooc", "muted"},
    {"p.col.slip", "slip", "muted"},
    {"p.col.gust", "gust", "muted"},
    {"p.col.benign", "benign", "muted"},
    {"p.col.ph5", "-5 m/s\xc2\xb2", "muted"},
    {"p.col.ph3", "-3 m/s\xc2\xb2", "muted"},
    {"p.runs.l", "runs", "muted"},
    {"p.runs.child", "1000", "muted"},
    {"p.runs.object", "1000", "muted"},
    {"p.runs.kill", "600", "muted"},
    {"p.runs.ooc", "400", "muted"},
    {"p.runs.slip", "300", "muted"},
    {"p.runs.gust", "200", "muted"},
    {"p.runs.benign", "1000", "muted"},
    {"p.runs.ph5", "1000", "muted"},
    {"p.runs.ph3", "1000", "muted"},
    {"p.v0.name", "AI alone", "ink"},
    {"p.v0.child", "18.0%", "ink"},
    {"p.v0.object", "14.9%", "ink"},
    {"p.v0.kill", "11.8%", "ink"},
    {"p.v0.ooc", "8.2%", "ink"},
    {"p.v0.slip", "7.3%", "ink"},
    {"p.v0.gust", "1.5%", "ink"},
    {"p.v0.benign", "0.0%", "ink"},
    {"p.v0.ph5", "1.8%", "ink"},
    {"p.v0.ph3", "10.1%", "ink"},
    {"p.v1.name", "Quiet brake rule", "ink"},
    {"p.v1.child", "16.6%", "ink"},
    {"p.v1.object", "13.7%", "ink"},
    {"p.v1.kill", "10.5%", "ink"},
    {"p.v1.ooc", "8.2%", "ink"},
    {"p.v1.slip", "7.3%", "ink"},
    {"p.v1.gust", "1.5%", "ink"},
    {"p.v1.benign", "0.0%", "ink"},
    {"p.v1.ph5", "2.1%", "ink"},
    {"p.v1.ph3", "10.3%", "ink"},
    {"p.v2.name", "Jumpy brake rule", "ink"},
    {"p.v2.child", "16.4%", "ink"},
    {"p.v2.object", "12.9%", "ink"},
    {"p.v2.kill", "9.8%", "ink"},
    {"p.v2.ooc", "8.8%", "ink"},
    {"p.v2.slip", "7.3%", "ink"},
    {"p.v2.gust", "1.5%", "ink"},
    {"p.v2.benign", "0.0%", "ink"},
    {"p.v2.ph5", "72.2%", "red"},
    {"p.v2.ph3", "73.5%", "red"},
    {"p.v3.name", "Foresight", "ink"},
    {"p.v3.child", "14.8%", "ink"},
    {"p.v3.object", "8.3%", "ink"},
    {"p.v3.kill", "9.5%", "ink"},
    {"p.v3.ooc", "8.8%", "ink"},
    {"p.v3.slip", "7.3%", "ink"},
    {"p.v3.gust", "1.5%", "ink"},
    {"p.v3.benign", "0.0%", "ink"},
    {"p.v3.ph5", "2.0%", "ink"},
    {"p.v3.ph3", "10.7%", "ink"},
    /* RESULTS-3's lead claim, with its last clause (PLAN.md, "Decided by the user") */
    {"p.c1",
     "Object, the lead result: foresight failed in 8.3% of 1000 runs, the best of five brake rules in 12.9% "
     "(brake-ttc-hand, chosen after the run, exact two-sided McNemar test on the same seeds, p = 3.5e-09), a rule "
     "that braked at -5 m/s\xc2\xb2 or harder for 72% of the benign pedestrians",
     "ink"},
    {"p.c2",
     "Child: foresight 14.8%, the same rule 16.4%, p = 0.048, not adjusted for testing two classes, child and object",
     "ink"},
    {"p.c3",
     "Post hoc, not part of the verdict: against the quiet brake rule, child 14.8% against 16.6% (p = 0.013), "
     "object 8.3% against 13.7% (p = 2.7e-12)",
     "ink"},
    {"p.c4",
     "Foresight's main failure mode: a child first seen just outside the corridor, 130 of its 148 child failures. "
     "Scope: child and object only, no slip or gust reflex",
     "ink"},
    /* p.c5, what the build was shown to be, by the source (SC_C5_SAME_HOST) */
    /* PLAN.md 13, risk 10, as it is written there */
    {"p.c6",
     "\"The AI is slow\" is configured: the network itself is small, and its 100 ms latency stands for a large "
     "model, while the imagination's work per cycle is real",
     "ink"},
};

/* p.c7: "This scene is one example: " and the scene's how-common line */
#define SC_C7_PREFIX "This scene is one example: "

/* scene 4 only: PLAN.md 4.2's sentence, verbatim (p.c8), and the scene's times (p.c9), with when the hazard is
   first sensed, so that p.c8 is not read as what happened to the hazard in this scene (DESIGN.md 5.3). p.c9's
   four times are strings made by feed_fixed with three decimals (scene_c9_text(), PLAN.md decision 50) */
#define SC_C8                                                                                                     \
    "150 ms after the AI's last command, foresight's loop starts a controlled stop and stops using the reflex; " \
    "until the last reflex expires, 1.0 s after its observation, its street thresholds still detect hazards, "   \
    "and a hazard in the path gets full braking."
#define SC_C9_FMT                                                                                              \
    "In this scene the four AIs are killed at %s s, restart at %s s and command again at %s s, and the %s " \
    "is first sensed at %s s, %s"

static const struct sc_text SC_PANEL_FOOT[] = {
    {"p.foot.names",
     "in RESULTS-3: AI alone is normal, the quiet brake rule brake-lane, the jumpy brake rule brake-ttc-hand", "muted"},
    {"p.foot.left", "ooc: hazards never imagined, a pedestrian from the left, an animal, a runner", "muted"},
    {"p.foot.right", "simulated time, simulated vehicles and sensors", "muted"},
};

/* the words of the sources of a command (DESIGN.md 3.5) */
enum { SRC_AI, SRC_RULE, SRC_REFLEX, SRC_LOOP, SRC_STOP };
static const char *const SC_SRC_NAME[5] = {"ai", "rule", "reflex", "loop", "stop"};
static const char *const SC_SRC_WORD[5] = {"the AI", "the rule", "the reflex", "the loop", "the controlled stop"};

#endif
