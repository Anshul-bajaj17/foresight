/*
 * The scene's stream (viewer/DESIGN.md 3 and 4; PLAN.md 7.2), shared by fs_scene, which records on the host
 * (src/sim/scene_main.c), and fs_rec, which records on QNX (src/rec/; decision 37). Moved here from scene_main.c
 * unchanged, apart from how each vehicle's ticks come in: fs_scene's from the host closed loop's observer
 * (fs_run_observe, scene_observe), fs_rec's from the truth object's records (truth.h, scene_take), each into the
 * same record of a tick (struct tick). From those it writes the scene's stream: the scene line, a frame every 5
 * ticks and at every event up to the end frame, the events in tick order (viewer/DESIGN.md 3.2 to 3.6). Every text
 * and number of the stream is made here; the viewer computes nothing. The texts that say where the scene was
 * recorded (the source, p.head.src2, foot.right, p.c5) follow the source given (DESIGN.md 1.3; decision 36, F-Q1);
 * nothing else does, so that a QNX recording's stream equals the host build's byte for byte apart from them
 * (tests/host/test_rec_stream.sh; scripts/record_scenes_qnx.sh). Simulated time only: nothing is timed.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scene.h"

#include "feed.h"
#include "fs_const.h"
#include "fs_math.h"
#include "fs_sched.h"
#include "hold.h"
#include "reflex.h"
#include "reflex_tick.h"
#include "rules.h"
#include "run.h"
#include "scenario.h"
#include "scene_text.h"
#include "world.h"

enum { RX_NONE, RX_VALID, RX_UNUSED, RX_EXPIRED };
static const char *const RX_NAME[4] = {"none", "valid", "unused", "expired"};
enum { AI_RUNNING, AI_KILLED, AI_RESTARTING };
static const char *const AI_NAME[3] = {"RUNNING", "KILLED", "RESTARTING"};

/* one vehicle at one tick, as the observer was shown it (index n: the state after the last step) */
struct tick {
    double front, yf, epsi, vx, s, ey;  /* the world before the tick's step */
    double u[2];                        /* the command applied at the tick */
    int src[2];                         /* the sources (SRC_*) of its steering and of its acceleration */
    int mode, late, wd, rx, trig;       /* foresight's mode; the AI late; the watchdog; the reflex; a rule braking */
    int ncmd, nreflex, rx_model;        /* adopted at the tick; the reflex in use has a fit */
    double rx_tobs;                     /* the reflex in use: its observation's time */
    int obj_exists, obj_started;
    double obj_x, obj_y, obj_speed;
    double onc;
    int has_next;                       /* the scheduler holds an output not yet released after the tick */
    int next_rel_tick;                  /* the earliest one's release tick (fs_first_tick_release of its time) */
};

struct hard {
    int start, end;
    double a_min;
};

#define MAX_HARD 64
#define MAX_STOP 8

struct veh {
    int v;
    struct fs_outcome out;
    double (*us)[2];
    struct tick *tk;
    int n, bad;
    unsigned char *got;                 /* fs_rec: the ticks whose record has come (the final record at n) */
    struct fs_truth fin;                /* fs_rec: the final record */
    int has_t_det, has_t_zone, has_t_onset;
    double t_det, t_zone, t_onset, min_clear;
    /* what the producer derives (viewer/DESIGN.md 3.6) */
    int has_hz, k0;                     /* the hazard first sensed (t_hz), at tick k0 */
    double t_hz;
    const char *how;
    int k_react, k_steer, k_brake;      /* -1: none */
    const char *what;
    int has_stop_dist, k_stopped;
    double stop_dist, stop_gap;         /* STOPPED: the distance from the box to the hazard's edge, at the stop */
    int nhard;
    struct hard hard[MAX_HARD];
    int k_phantom;                      /* the start of the first hard run before k0; -1: none */
    int nstop;
    int stop_k[MAX_STOP];               /* the controlled stop's starts */
    const char *word, *word_attr;
    char detail[64];
};

struct obs {
    struct veh *V;
    int cap;
};

static int scene_no;
static const struct sc_scene *SD;
static struct fs_scenario scn;
static struct veh VV[4];
static double s0;                       /* the window's origin: object 0's x less 40 m */
static int max_n, k_seen_min = -1, show_end, slow_a, slow_b;

/* x with d decimals as Python's "%.<d>f" gives it (feed_fixed: our own rounding, not the C library's printf, so
   that a recording on QNX is the host build's stream byte for byte; viewer/DESIGN.md 3.7), in one of four buffers
   used in turn */
static const char *fx(double x, int d)
{
    static char bufs[4][FEED_FIXED_LEN];
    static int i;
    i = (i + 1) & 3;
    feed_fixed(x, d, bufs[i]);
    return bufs[i];
}
static int k_kill = -1, k_restart = -1, k_first = -1;
static int *next_adopt;                 /* the first tick after k with a command adopted; -1: none */
static unsigned char *adopt;

/* llround(x): the nearest integer, halves away from zero (exact for |x| < 2^52; the C library is not
   linked, as for fs_equiv) */
static long long round_away(double x)
{
    long long t = (long long)x;
    double f = x - (double)t;
    return f >= 0.5 ? t + 1 : f <= -0.5 ? t - 1 : t;
}

static long long mm(double x)
{
    return round_away(x * 1000.0);
}

static long long fpos(double s)
{
    return round_away((s - s0) * 1000.0);
}

/* ------------------------------------------------------------------------------------- the observer */

void scene_observe(const struct fs_tick_view *v, void *ctx)
{
    struct obs *o = ctx;
    struct veh *V = o->V;
    int k = v->k;
    if (k < 0 || k > o->cap) {
        V->bad = 1;
        return;
    }
    struct tick *T = &V->tk[k];
    const struct fs_world *w = v->w;
    T->front = fs_world_front(w);
    T->epsi = w->x[X_EPSI];
    T->yf = w->x[X_EY] + FS_FRONT * fs_sin(w->x[X_EPSI]);
    T->vx = w->x[X_VX];
    T->s = w->x[X_S];
    T->ey = w->x[X_EY];
    T->has_next = v->has_next;
    T->next_rel_tick = v->has_next ? fs_first_tick_release(v->next_rel) : 0;
    if (w->nobjs > 0) {
        const struct fs_obj *ob = &w->objs[0];
        T->obj_started = ob->started;
        T->obj_exists = ob->started || !ob->spec.appear;
        T->obj_x = ob->x;
        T->obj_y = ob->y;
        T->obj_speed = ob->started ? ob->speed : 0.0;
    }
    T->onc = w->has_onc ? w->onc_front : 0.0;
    T->u[0] = v->u[0];
    T->u[1] = v->u[1];
    if (v->final) {
        V->n = k;
        V->has_t_det = w->has_t_det;
        V->t_det = w->t_det;
        V->has_t_zone = w->has_t_zone;
        V->t_zone = w->t_zone;
        V->has_t_onset = w->has_t_onset;
        V->t_onset = w->t_onset;
        V->min_clear = w->min_clear;
        return;
    }
    const struct fs_hold *h = v->hold;
    /* the loop's own expressions: late as reflex_tick.c's stall, the watchdog as hold.h's */
    T->late = fs_hold_late(h, v->t);
    T->wd = fs_hold_silent(h, v->t);
    T->mode = v->mode;
    T->ncmd = v->ncmd;
    T->nreflex = v->nreflex;
    T->trig = v->rule ? v->rule->has_trig : 0;
    int base = V->v == FS_VEH_FORESIGHT ? (T->late ? SRC_STOP : SRC_AI) : (T->wd ? SRC_STOP : SRC_AI);
    T->src[0] = T->src[1] = base;
    if (v->rule && v->rule->has_trig) T->src[1] = SRC_RULE;
    if (v->loop) {
        const struct fs_reflex *R = v->loop->R;
        T->rx = !R ? RX_NONE : v->t > R->t_obs + FS_T_VALID ? RX_EXPIRED : T->late ? RX_UNUSED : RX_VALID;
        T->rx_tobs = R ? R->t_obs : 0.0;
        T->rx_model = R ? R->has_model : 0;
        switch (v->mode) {
        case FS_MODE_AI:
            T->src[0] = T->src[1] = SRC_AI;
            break;
        case FS_MODE_REFLEX:
            for (int c = 0; c < 2; c++) T->src[c] = v->u[c] != h->cmd[c] ? SRC_REFLEX : SRC_AI;
            break;
        case FS_MODE_BRAKE:
            T->src[1] = SRC_LOOP;
            break;
        case FS_MODE_STOP:
            T->src[0] = T->src[1] = SRC_STOP;
            break;
        default:                            /* FS_MODE_HOLD: the held command, or the stop when late */
            break;
        }
    }
}

/* ---------------------------------------------------------------------------------- what is derived */

static double max2(double a, double b)
{
    return b > a ? b : a;
}

/* the distance from the vehicle's box to the hazard's circle at a tick: world.c's check(), the measure of
   min_clear and of RESULTS-3's distances (the hazard's edge, not its centre) */
static double edge_gap(const struct tick *T)
{
    double c = fs_cos(T->epsi), si = fs_sin(T->epsi);
    double dx = T->obj_x - T->s, dy = T->obj_y - T->ey;
    double bx = dx * c + dy * si, by = -dx * si + dy * c;
    double ddx = max2(max2(-FS_REAR - bx, bx - FS_FRONT), 0.0);
    double ddy = max2(max2(-FS_HALF_W - by, by - FS_HALF_W), 0.0);
    return fs_hypot(ddx, ddy) - scn.objs[0].r;
}

static void derive(struct veh *V)
{
    int n = V->n;
    double t0 = 0.0;
    int has = 0;
    /* run.py: t0 = min(t_det, t_zone) over those that exist (the first if equal), else t_onset; then
       min(t0, t_onset) */
    if (V->has_t_det) {
        t0 = V->t_det;
        V->how = "track";
        has = 1;
    }
    if (V->has_t_zone && (!has || V->t_zone < t0)) {
        t0 = V->t_zone;
        V->how = "zone";
        has = 1;
    }
    if (V->has_t_onset && (!has || V->t_onset < t0)) {
        t0 = V->t_onset;
        V->how = "onset";
        has = 1;
    }
    V->has_hz = has;
    V->t_hz = t0;
    V->k0 = has ? (int)fs_round_even(t0 / FS_DT) : -1;   /* int(round(t0 / DT)) */
    V->k_react = V->k_steer = V->k_brake = V->k_stopped = -1;
    V->what = NULL;
    int k0 = V->k0;
    if (has && 0 < k0 && k0 < n) {
        const double *ref = V->us[k0 - 1];
        for (int k = k0; k < n; k++) {
            double dd = fabs(V->us[k][0] - ref[0]), da = V->us[k][1] - ref[1];
            if (V->k_react < 0 && (dd > 0.01 || da < -1.0)) {
                V->k_react = k;
                V->what = da < -1.0 ? (dd > 0.01 ? "both" : "brake") : "steer";
            }
            if (V->k_brake < 0 && da < -1.0) V->k_brake = k;
            if (V->k_steer < 0 && dd > 0.02) V->k_steer = k;
            if (V->k_stopped < 0 && V->tk[k].vx < 0.05) {
                V->k_stopped = k;
                V->has_stop_dist = 1;
                V->stop_dist = V->tk[k].s - V->tk[k0].s;
                V->stop_gap = edge_gap(&V->tk[k]);
            }
        }
    }
    /* hard braking: each run of applied a <= -5 m/s^2 of 20 ticks or more */
    V->nhard = 0;
    for (int k = 0; k < n;) {
        if (!(V->us[k][1] <= -5.0)) {
            k++;
            continue;
        }
        int a = k;
        double lo = V->us[k][1];
        while (k < n && V->us[k][1] <= -5.0) {
            if (V->us[k][1] < lo) lo = V->us[k][1];
            k++;
        }
        if (k - a >= 20 && V->nhard < MAX_HARD) V->hard[V->nhard++] = (struct hard){a, k - 1, lo};
    }
    V->k_phantom = -1;
    if (V->nhard > 0 && (!has || V->hard[0].start < k0)) V->k_phantom = V->hard[0].start;
    /* the controlled stop: foresight's when the AI is late, the others' at the watchdog */
    V->nstop = 0;
    for (int k = 0; k < n; k++) {
        int on = V->v == FS_VEH_FORESIGHT ? V->tk[k].late : V->tk[k].wd;
        int was = k > 0 && (V->v == FS_VEH_FORESIGHT ? V->tk[k - 1].late : V->tk[k - 1].wd);
        if (on && !was && V->nstop < MAX_STOP) V->stop_k[V->nstop++] = k;
    }
    /* the outcome (viewer/DESIGN.md 3.5) */
    const struct fs_outcome *o = &V->out;
    switch (o->end) {
    case FS_END_OBJECT:
        V->word = "HIT";
        snprintf(V->detail, sizeof V->detail, "at %s km/h", fx(o->impact * 3.6, 0));
        break;
    case FS_END_PARKED:
        V->word = "HIT";
        snprintf(V->detail, sizeof V->detail, "a parked car at %s km/h", fx(o->impact * 3.6, 0));
        break;
    case FS_END_ONCOMING:
        V->word = "HIT";
        snprintf(V->detail, sizeof V->detail, "the oncoming car at %s km/h", fx(o->impact * 3.6, 0));
        break;
    case FS_END_ROAD:
    case FS_END_SPIN:
        V->word = o->end == FS_END_ROAD ? "OFF THE ROAD" : "SPUN";
        snprintf(V->detail, sizeof V->detail, "at %s km/h", fx(o->impact * 3.6, 0));
        break;
    default:
        if (SD->benign) {
            if (o->hard_ms >= 20) {
                V->word = "PHANTOM";
                snprintf(V->detail, sizeof V->detail, "braked %d ms for no one", o->hard_ms);
            } else {
                V->word = "DROVE ON";
                snprintf(V->detail, sizeof V->detail, "%s km/h", fx(o->v_end * 3.6, 0));
            }
        } else if (V->has_stop_dist) {
            V->word = "STOPPED";
            snprintf(V->detail, sizeof V->detail, "%s m short", fx(V->stop_gap, 1));
        } else {
            V->word = "AVOIDED";
            snprintf(V->detail, sizeof V->detail, "%s m clear", fx(V->min_clear, 1));
        }
    }
    V->word_attr = !strcmp(V->word, "PHANTOM")                                       ? "block-amber"
                   : !strcmp(V->word, "AVOIDED") || !strcmp(V->word, "DROVE ON") ||
                           !strcmp(V->word, "STOPPED")                               ? "green"
                                                                                     : "block-red";
}

/* ------------------------------------------------------------------------------------------- events */

enum {
    E_AI_KILLED, E_AI_RESTART, E_AI_FIRST, E_SLOW_START, E_SLOW_END, E_SHOW_END, E_HZ_APPEAR, E_HZ_MOVE, E_HZ_SEEN,
    E_CMD, E_RX_ADOPT, E_RX_EXPIRED, E_LATE, E_WATCHDOG, E_STOP, E_TRIG, E_REL, E_MODE, E_REACT, E_STEER, E_BRAKE,
    E_HARD_START, E_HARD_END, E_END, E_N
};
static const char *const EV_NAME[E_N] = {
    "ai.killed", "ai.restart", "ai.first", "slow.start", "slow.end", "show.end", "hazard.appear", "hazard.move",
    "hazard.seen", "cmd.adopt", "reflex.adopt", "reflex.expired", "ai.late", "ai.watchdog", "stop.start",
    "rule.trigger", "rule.release", "mode", "react", "steer.first", "brake.first", "hard.start", "hard.end", "end"};

struct ev {
    int tick, veh, type, seq;
    long long a, b;
    double x;
    const char *s;
};

static struct ev *evs;
static int nev, cap_ev;

static int add(int tick, int veh, int type, long long a, long long b, double x, const char *s)
{
    if (nev == cap_ev) {
        int c = cap_ev ? 2 * cap_ev : 4096;
        struct ev *e = realloc(evs, sizeof *e * (size_t)c);
        if (!e) return -1;
        evs = e;
        cap_ev = c;
    }
    evs[nev] = (struct ev){tick, veh, type, nev, a, b, x, s};
    nev++;
    return 0;
}

static int ev_cmp(const void *pa, const void *pb)
{
    const struct ev *a = pa, *b = pb;
    if (a->tick != b->tick) return a->tick < b->tick ? -1 : 1;
    if (a->veh != b->veh) return a->veh < b->veh ? -1 : 1;
    if (a->type != b->type) return a->type < b->type ? -1 : 1;
    return a->seq < b->seq ? -1 : a->seq > b->seq;
}

static int make_events(void)
{
    int r = 0;
    if (scn.has_kill) {
        r |= add(k_kill, -1, E_AI_KILLED, 0, 0, 0, NULL);
        r |= add(k_restart, -1, E_AI_RESTART, 0, 0, 0, NULL);
        r |= add(k_first, -1, E_AI_FIRST, 0, 0, 0, NULL);
    }
    r |= add(slow_a, -1, E_SLOW_START, 0, 0, 0, NULL);
    r |= add(slow_b, -1, E_SLOW_END, 0, 0, 0, NULL);
    r |= add(show_end, -1, E_SHOW_END, 0, 0, 0, NULL);
    for (int i = 0; i < 4; i++) {
        struct veh *V = &VV[i];
        const struct tick *T = V->tk;
        int fore = V->v == FS_VEH_FORESIGHT, rules = V->v == FS_VEH_LANE || V->v == FS_VEH_TTC_HAND;
        for (int k = 0; k < V->n; k++) {
            if (scn.nobjs > 0 && k > 0) {
                if (scn.objs[0].appear && T[k].obj_exists && !T[k - 1].obj_exists)
                    r |= add(k, i, E_HZ_APPEAR, fpos(T[k].obj_x), mm(T[k].obj_y), 0, NULL);
                /* moving as the frames' hz state 2 shows it: started, and its speed more than 0 (a pedestrian
                   who stands is started by its trigger but never moves) */
                int mv = T[k].obj_started && T[k].obj_speed > 0.0, mv0 = T[k - 1].obj_started && T[k - 1].obj_speed > 0.0;
                if (mv && !mv0) r |= add(k, i, E_HZ_MOVE, 0, 0, 0, NULL);
            }
            if (T[k].ncmd) r |= add(k, i, E_CMD, 0, 0, 0, NULL);
            if (fore && T[k].nreflex) r |= add(k, i, E_RX_ADOPT, T[k].rx_model, 0, T[k].rx_tobs, NULL);
            if (fore && T[k].rx == RX_EXPIRED && (k == 0 || T[k - 1].rx != RX_EXPIRED))
                r |= add(k, i, E_RX_EXPIRED, 0, 0, 0, NULL);
            if (T[k].late && (k == 0 || !T[k - 1].late)) r |= add(k, i, E_LATE, 0, 0, 0, NULL);
            if (T[k].wd && (k == 0 || !T[k - 1].wd)) r |= add(k, i, E_WATCHDOG, 0, 0, 0, NULL);
            if (rules && T[k].trig && (k == 0 || !T[k - 1].trig)) r |= add(k, i, E_TRIG, 0, 0, 0, NULL);
            if (rules && !T[k].trig && k > 0 && T[k - 1].trig) r |= add(k, i, E_REL, 0, 0, 0, NULL);
            if (fore && k > 0 && T[k].mode != T[k - 1].mode) r |= add(k, i, E_MODE, T[k].mode, T[k - 1].mode, 0, NULL);
        }
        for (int j = 0; j < V->nstop; j++) r |= add(V->stop_k[j], i, E_STOP, fpos(T[V->stop_k[j]].front), 0, 0, NULL);
        if (V->has_hz && V->k0 >= 0 && V->k0 <= V->n)
            r |= add(V->k0, i, E_HZ_SEEN, fpos(T[V->k0].front), 0, 0, V->how);
        if (V->k_react >= 0) r |= add(V->k_react, i, E_REACT, V->k_react - V->k0, 0, 0, V->what);
        if (V->k_steer >= 0)
            r |= add(V->k_steer, i, E_STEER, V->k_steer - V->k0, fpos(T[V->k_steer].front), 0,
                     SC_SRC_NAME[T[V->k_steer].src[0]]);
        if (V->k_brake >= 0)
            r |= add(V->k_brake, i, E_BRAKE, V->k_brake - V->k0, fpos(T[V->k_brake].front), 0,
                     SC_SRC_NAME[T[V->k_brake].src[1]]);
        for (int j = 0; j < V->nhard; j++) {
            r |= add(V->hard[j].start, i, E_HARD_START, 0, 0, 0, SC_SRC_NAME[T[V->hard[j].start].src[1]]);
            r |= add(V->hard[j].end, i, E_HARD_END, mm(V->hard[j].a_min), 0, 0, NULL);
        }
        r |= add(V->n, i, E_END, 0, 0, 0, NULL);
    }
    if (r) return -1;
    qsort(evs, (size_t)nev, sizeof *evs, ev_cmp);
    return 0;
}

static void write_event(const struct ev *e)
{
    char hx[FEED_HEX_LEN];
    feed_begin();
    feed_str("t", "event");
    feed_str("type", EV_NAME[e->type]);
    feed_int("veh", e->veh);
    feed_int("tick", e->tick);
    switch (e->type) {
    case E_HZ_APPEAR:
        feed_int("x_mm", e->a);
        feed_int("y_mm", e->b);
        break;
    case E_HZ_SEEN:
        feed_str("how", e->s);
        feed_int("m_mm", e->a);
        break;
    case E_REACT:
        feed_int("ms", e->a);
        feed_str("what", e->s);
        break;
    case E_STEER:
    case E_BRAKE:
        feed_int("ms", e->a);
        feed_str("by", e->s);
        feed_int("m_mm", e->b);
        break;
    case E_HARD_START:
        feed_str("by", e->s);
        break;
    case E_HARD_END:
        feed_int("a_min", e->a);
        break;
    case E_MODE:
        feed_int("mode", e->a);
        feed_int("from", e->b);
        break;
    case E_RX_ADOPT:
        feed_hex("t_obs_hex", e->x);
        feed_int("model", e->a);
        break;
    case E_STOP:
        feed_int("m_mm", e->a);
        break;
    case E_END: {
        const struct veh *V = &VV[e->veh];
        const struct fs_outcome *o = &V->out;
        feed_str("end", FS_END_NAMES[o->end]);
        feed_hex("t_end_hex", o->t_end);
        feed_hex("impact_hex", o->impact);
        feed_hex("v_end_hex", o->v_end);
        feed_int("hard_ms", o->hard_ms);
        feed_int("brake3_ms", o->brake3_ms);
        /* the reference records a rule's first trigger only for brake-ttc-hand (run.py: BrakeRule2 or
           brake-ttc*); brake-lane's is in its rule.trigger events */
        if (V->v == FS_VEH_TTC_HAND && o->has_trig)
            feed_hex("trig_hex", o->trig);
        else
            feed_null("trig_hex");
        feed_int("min_clear_mm", mm(V->min_clear));
        int in = V->has_hz && 0 < V->k0 && V->k0 < V->n;
        if (in && V->k_react >= 0) feed_int("react_ms", V->k_react - V->k0); else feed_null("react_ms");
        if (in && V->k_brake >= 0) feed_int("react_brake_ms", V->k_brake - V->k0); else feed_null("react_brake_ms");
        if (in && V->k_steer >= 0) feed_int("react_steer_ms", V->k_steer - V->k0); else feed_null("react_steer_ms");
        if (V->has_hz) feed_int("t_hz_tick", V->k0); else feed_null("t_hz_tick");
        snprintf(hx, sizeof hx, "0x%016llx", (unsigned long long)o->digest);
        feed_str("digest", hx);
        feed_str("word", V->word);
        feed_str("detail", V->detail);
        break;
    }
    default:
        break;
    }
    feed_end();
}

/* ------------------------------------------------------------------------------------------- frames */

static int ai_state(int k)
{
    if (!scn.has_kill) return AI_RUNNING;
    if (k >= k_kill && k < k_restart) return AI_KILLED;
    if (k >= k_restart && k < k_first) return AI_RESTARTING;
    return AI_RUNNING;
}

/* the stats slots of vehicle i as of tick k (viewer/DESIGN.md 3.5) */
static void stats(int i, int k)
{
    const struct veh *V = &VV[i];
    char key[32];
    const char *lab[3], *vat[3];
    char vals[3][48];
    int ns = 0;
    if (SD->benign) {
        const struct hard *h = V->nhard > 0 ? &V->hard[0] : NULL;
        lab[ns] = "hard braking";
        if (!h || k < h->start) {
            snprintf(vals[ns], sizeof vals[ns], "none");
            vat[ns++] = "ink";
        } else {
            snprintf(vals[ns], sizeof vals[ns], "%s m/s\xc2\xb2", fx(h->a_min, 1));
            vat[ns++] = "amber";
            lab[ns] = "braked by";
            snprintf(vals[ns], sizeof vals[ns], "%s", SC_SRC_WORD[V->tk[h->start].src[1]]);
            vat[ns++] = "ink";
        }
    } else {
        lab[ns] = "reacted";
        if (V->k_react >= 0 && k >= V->k_react) {
            snprintf(vals[ns], sizeof vals[ns], "+%d ms", V->k_react - V->k0);
            vat[ns++] = "ink";
        } else {
            snprintf(vals[ns], sizeof vals[ns], "not yet");
            vat[ns++] = "muted";
        }
        int st = V->k_steer >= 0 && k >= V->k_steer, br = V->k_brake >= 0 && k >= V->k_brake;
        int steer_first = st && (!br || V->k_steer <= V->k_brake);
        for (int pass = 0; pass < 2; pass++) {
            int steer = pass == 0 ? steer_first : !steer_first;
            if (steer && st) {
                lab[ns] = "steered by";
                snprintf(vals[ns], sizeof vals[ns], "%s", SC_SRC_WORD[V->tk[V->k_steer].src[0]]);
                vat[ns++] = "ink";
            } else if (!steer && br) {
                lab[ns] = "braked by";
                snprintf(vals[ns], sizeof vals[ns], "%s", SC_SRC_WORD[V->tk[V->k_brake].src[1]]);
                vat[ns++] = "ink";
            }
        }
    }
    for (int s = 0; s < ns; s++) {
        snprintf(key, sizeof key, "v%d.s%d.l", i, s + 1);
        feed_text(key, lab[s], "muted");
        snprintf(key, sizeof key, "v%d.s%d.v", i, s + 1);
        feed_text(key, vals[s], vat[s]);
    }
}

static int frame_no;

struct strip_tick {
    int k, kind;
};

static void write_veh(int i, int k)
{
    const struct veh *V = &VV[i];
    int ended = k >= V->n;
    const struct tick *T = &V->tk[ended ? V->n : k], *C = &V->tk[ended ? V->n - 1 : k];
    int fore = V->v == FS_VEH_FORESIGHT, end = V->out.end;
    feed_obj(NULL);
    feed_int("f", fpos(T->front));
    feed_int("yf", mm(T->yf));
    feed_int("psi", mm(T->epsi));
    feed_int("v", mm(T->vx));
    feed_int("a", mm(C->u[1]));
    feed_int("d", mm(C->u[0]));
    feed_int("brk", C->u[1] <= -1.0);
    feed_str("src", SC_SRC_NAME[C->src[1] != SRC_AI ? C->src[1] : C->src[0]]);
    feed_int("mode", fore ? C->mode : -1);
    feed_str("ai", AI_NAME[ai_state(k)]);
    feed_int("late", C->late);
    feed_int("wd", C->wd);
    feed_str("rx", fore ? RX_NAME[C->rx] : "");
    feed_str("end", ended ? FS_END_NAMES[end] : "");
    feed_int("hit", ended && (end == FS_END_OBJECT || end == FS_END_PARKED || end == FS_END_ONCOMING));
    /* the strip's ticks so far, by tick (stop, phantom, seen, brake at one tick) */
    struct strip_tick tl[4];
    int nt = 0;
    if (V->nstop > 0) tl[nt++] = (struct strip_tick){V->stop_k[0], 0};
    if (V->k_phantom >= 0) tl[nt++] = (struct strip_tick){V->k_phantom, 1};
    if (V->has_hz && V->k0 >= 0 && V->k0 <= V->n) tl[nt++] = (struct strip_tick){V->k0, 2};
    if (V->k_brake >= 0) tl[nt++] = (struct strip_tick){V->k_brake, 3};
    static const char *const KIND[4] = {"stop", "phantom", "seen", "brake"};
    feed_arr("ticks");
    for (int pass = 0; pass < nt; pass++) {
        int best = -1;
        for (int j = 0; j < nt; j++)
            if (tl[j].k >= 0 && (best < 0 || tl[j].k < tl[best].k || (tl[j].k == tl[best].k && tl[j].kind < tl[best].kind)))
                best = j;
        if (best < 0) break;
        if (tl[best].k <= k) {
            feed_arr(NULL);
            feed_int(NULL, fpos(V->tk[tl[best].k].front));
            feed_str(NULL, KIND[tl[best].kind]);
            feed_close();
        }
        tl[best].k = -1;
    }
    feed_close();
    feed_arr("hz");
    if (scn.nobjs > 0) {
        int state = ended && end == FS_END_OBJECT ? 3 : !T->obj_exists ? 0 : T->obj_started && T->obj_speed > 0.0 ? 2 : 1;
        feed_arr(NULL);
        feed_str(NULL, SD->hazard);
        feed_int(NULL, fpos(T->obj_x));
        feed_int(NULL, mm(T->obj_y));
        feed_int(NULL, state);
        feed_close();
    }
    feed_close();
    if (scn.has_onc) feed_int("onc", fpos(T->onc));
    /* the gap mark's far end: the front at the stop plus the distance to the hazard's edge, which the label gives */
    if (!strcmp(V->word, "STOPPED") && V->k_stopped >= 0 && k >= V->k_stopped)
        feed_int("gap", fpos(V->tk[V->k_stopped].front + V->stop_gap));
    feed_close();
}

/* the ticks to the running AI's next command (DESIGN.md 3.5): the earliest output its scheduler holds after the
   tick, as the run of a vehicle that has not ended before the tick shows it (the AI alone's and the brake rules'
   schedulers hold commands only; foresight's holds its reflexes too, released with the commands, FS_LF = FS_L);
   when none holds one (before the AI's first cycle), the next command adopted. A kill loses what is held, and a
   run may end before its release: so this is the command the AI is due to give, which is the next one adopted
   only when neither happens. */
static int due_running(int k)
{
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < 4; i++) {
            const struct veh *V = &VV[i];
            if ((V->v == FS_VEH_FORESIGHT) != (pass == 1) || k > V->n) continue;
            if (V->tk[k].has_next) return V->tk[k].next_rel_tick - k;
        }
    return next_adopt[k] >= 0 ? next_adopt[k] - k : -1;
}

static void write_frame(int k, int is_end, int has_event)
{
    char b[96];
    int st = ai_state(k), kk = k;
    feed_begin();
    feed_str("t", "frame");
    feed_str("why", is_end ? "end" : has_event ? "event" : "tick");
    feed_int("n", ++frame_no);
    feed_int("tick", k);
    feed_int("slow", !is_end && k >= slow_a && k <= slow_b);
    feed_obj("texts");
    if (is_end) {
        feed_text("top.left", "finished", "muted");
    } else {
        if (k_seen_min < 0 || k < k_seen_min)
            snprintf(b, sizeof b, "%s not seen", SD->hazard);
        else
            snprintf(b, sizeof b, "%s seen +%s s", SD->hazard, fx((k - k_seen_min) / 1000.0, 2));
        feed_text("top.left", b, "muted");
        feed_text("top.ai", st == AI_KILLED ? "AI killed" : st == AI_RESTARTING ? "AI restarting" : "next AI command",
                  st == AI_KILLED ? "red" : "muted");
        int d = st == AI_RUNNING ? due_running(k) : st == AI_RESTARTING && next_adopt[k] >= 0 ? next_adopt[k] - k : -1;
        if (d >= 0) {
            snprintf(b, sizeof b, "in %d ms", d);
            feed_text("top.due", b, "ink");
        }
    }
    for (int i = 0; i < 4; i++) {
        const struct veh *V = &VV[i];
        char key[32];
        stats(i, kk);
        snprintf(key, sizeof key, "v%d.word", i);
        if (is_end || k >= V->n) {
            /* the end frame, and a run that has ended: its outcome */
            feed_text(key, V->word, V->word_attr);
            snprintf(key, sizeof key, "v%d.detail", i);
            feed_text(key, V->detail, "ink");
            if (!strcmp(V->word, "STOPPED")) {
                snprintf(b, sizeof b, "%s m", fx(V->stop_gap, 1));
                snprintf(key, sizeof key, "v%d.gap", i);
                feed_text(key, b, "green");
            }
        } else {
            int brk = V->tk[k].u[1] <= -1.0;
            feed_text(key, brk ? "BRAKING" : "DRIVING", brk ? "magenta" : "muted");
            snprintf(key, sizeof key, "v%d.detail", i);
            snprintf(b, sizeof b, "%s km/h", fx(V->tk[k].vx * 3.6, 0));
            feed_text(key, b, "ink");
        }
    }
    feed_close();
    feed_obj("nums");
    int due = st == AI_RUNNING ? due_running(k) : -1;
    int bar = !is_end && st == AI_RUNNING && due >= 0 ? (100 - due) * 10 : 0;
    feed_int("ai_bar", bar < 0 ? 0 : bar > 1000 ? 1000 : bar);
    feed_int("ai_out", !is_end && st != AI_RUNNING);
    feed_close();
    feed_arr("veh");
    for (int i = 0; i < 4; i++) write_veh(i, k);
    feed_close();
    feed_end();
}

/* ----------------------------------------------------------------------------------------- the scene */

static void labels_and_panel(int source)
{
    const char *src = source == SC_SRC_QNX ? SC_SOURCE_QNX : SC_SOURCE_HOST;
    char b[512], c[512];
    feed_obj("labels");
    snprintf(b, sizeof b, "Scene %d of %d", scene_no, SC_NSCENES);
    feed_text("head.scene", b, "muted");
    feed_text("head.title", SD->title, "ink");
    snprintf(b, sizeof b, "seed %ld", SD->seed);
    feed_text("head.seed", b, "muted");
    feed_text("head.common", SD->common, "muted");
    snprintf(b, sizeof b, "%s seen", SD->hazard);
    feed_text("tick.seen", b, "muted");
    for (size_t j = 0; j < sizeof SC_LABELS / sizeof SC_LABELS[0]; j++)
        feed_text(SC_LABELS[j].key, SC_LABELS[j].text, SC_LABELS[j].attr);
    if (scene_no == 5)
        for (size_t j = 0; j < sizeof SC_CAPS5 / sizeof SC_CAPS5[0]; j++)
            feed_text(SC_CAPS5[j].key, SC_CAPS5[j].text, SC_CAPS5[j].attr);
    /* what this build was shown to be, by where it was recorded (scene_text.h; decision 36, F-Q1) */
    feed_text("foot.right", source == SC_SRC_QNX ? SC_FOOT_SAME_QNX : SC_FOOT_SAME_HOST, "muted");
    feed_close();
    feed_obj("panel");
    snprintf(b, sizeof b, "Scene %d of %d", scene_no, SC_NSCENES);
    feed_text("p.head.scene", b, "muted");
    snprintf(b, sizeof b, "this scene: %s", src);
    feed_text("p.head.src2", b, "muted");
    for (size_t j = 0; j < sizeof SC_PANEL / sizeof SC_PANEL[0]; j++)
        feed_text(SC_PANEL[j].key, SC_PANEL[j].text, SC_PANEL[j].attr);
    feed_text("p.c5", source == SC_SRC_QNX ? SC_C5_SAME_QNX : SC_C5_SAME_HOST, "ink");
    snprintf(c, sizeof c, "%s%s", SC_C7_PREFIX, SD->common);
    feed_text("p.c7", c, "ink");
    if (scn.has_kill) {
        feed_text("p.c8", SC_C8, "ink");
        const char *when = k_seen_min >= k_first ? "after they command again"
                           : k_seen_min >= k_kill ? "before they command again"
                                                  : "before they are killed";
        scene_c9_text(c, sizeof c, scn.t_kill, scn.t_restart, fs_tick_time(k_first), SD->hazard,
                      k_seen_min >= 0 ? fs_tick_time(k_seen_min) : -1.0, when);
        feed_text("p.c9", c, "muted");
    }
    for (size_t j = 0; j < sizeof SC_PANEL_FOOT / sizeof SC_PANEL_FOOT[0]; j++)
        feed_text(SC_PANEL_FOOT[j].key, SC_PANEL_FOOT[j].text, SC_PANEL_FOOT[j].attr);
    feed_close();
}

static void write_scene_line(int source)
{
    feed_begin();
    feed_str("t", "scene");
    feed_str("demo", SC_DEMO);
    feed_int("scene", scene_no);
    feed_int("of", SC_NSCENES);
    feed_int("seed", SD->seed);
    feed_str("cls", SD->cls);
    feed_str("hazard", SD->hazard);
    feed_str("title", SD->title);
    feed_str("source", source == SC_SRC_QNX ? SC_SOURCE_QNX : SC_SOURCE_HOST);
    feed_str("common", SD->common);
    feed_str("common_src", SC_COMMON_SRC);
    feed_str("rates_src", SC_RATES_SRC);
    feed_arr("vehicles");
    for (int i = 0; i < 4; i++) {
        feed_obj(NULL);
        feed_str("key", SC_VKEY[i]);
        feed_str("ref", SC_VREF[i]);
        feed_close();
    }
    feed_close();
    feed_obj("window");
    feed_int("s0_mm", mm(s0));
    feed_hex("s0_hex", s0);
    feed_int("len_mm", 50000);
    feed_close();
    feed_int("frame_ticks", 5);
    feed_int("show_end", show_end);
    feed_arr("slow");
    feed_int(NULL, slow_a);
    feed_int(NULL, slow_b);
    feed_close();
    if (scn.has_kill) {
        feed_obj("kill");
        feed_int("tick", k_kill);
        feed_int("restart_tick", k_restart);
        feed_int("first_cmd_tick", k_first);
        feed_hex("t_kill_hex", scn.t_kill);
        feed_hex("t_restart_hex", scn.t_restart);
        feed_close();
    } else {
        feed_null("kill");
    }
    feed_arr("parked");
    for (int j = 0; j < scn.ncars; j++) {
        const double *c = scn.cars[j];
        if (!(c[1] > s0 - 5.0 && c[0] < s0 + 55.0)) continue;
        feed_arr(NULL);
        feed_int(NULL, fpos(c[0]));
        feed_int(NULL, fpos(c[1]));
        feed_int(NULL, mm(c[2]));
        feed_int(NULL, mm(c[3]));
        feed_close();
    }
    feed_close();
    labels_and_panel(source);
    feed_end();
}

/* ------------------------------------------------------------------------- the reference, fs_equiv */

struct ref {
    int found;
    char end[16], t_end[64], impact[64], trig[64], v_end[64];
    int hard, b3;
};

static int read_reference(const char *path, struct ref R[4])
{
    char line[1024], cls[16], veh[32];
    long seed;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    memset(R, 0, sizeof *R * 4);
    while (fgets(line, sizeof line, f)) {
        struct ref x;
        if (line[0] == '#') continue;
        if (sscanf(line, "%15s %ld %31s %15s %63s %63s %d %d %63s %63s", cls, &seed, veh, x.end, x.t_end, x.impact,
                   &x.hard, &x.b3, x.trig, x.v_end) != 10)
            continue;
        int v = fs_vehicle_index(veh);
        if (v < 0 || seed != SD->seed || strcmp(cls, SD->cls) != 0) continue;
        x.found = 1;
        R[v] = x;
    }
    fclose(f);
    return 0;
}

/* fs_equiv's digest for this scene's run of vehicle v: 1 and *dg if found and "same", 0 if not found,
   -1 if listed but not the same */
static int equiv_digest(const char *path, int v, unsigned long long *dg)
{
    char line[2048], cls[16], veh[32], same[8];
    long seed;
    int r = 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        const char *d = strstr(line, " digest=");
        if (sscanf(line, "run %15s %ld %31s %7s", cls, &seed, veh, same) != 4 || !d) continue;
        if (seed != SD->seed || strcmp(cls, SD->cls) != 0 || fs_vehicle_index(veh) != v) continue;
        if (strcmp(same, "same") != 0 || sscanf(d, " digest=%llx", dg) != 1) {
            r = -1;
            break;
        }
        r = 1;
        break;
    }
    fclose(f);
    return r;
}

/* ------------------------------------------------------------------------------------------ the API */

int scene_c9_text(char *out, size_t n, double t_kill, double t_restart, double t_cmd, const char *hazard,
                  double t_seen, const char *when)
{
    char a[FEED_FIXED_LEN], b[FEED_FIXED_LEN], c[FEED_FIXED_LEN], d[FEED_FIXED_LEN];
    feed_fixed(t_kill, 3, a);
    feed_fixed(t_restart, 3, b);
    feed_fixed(t_cmd, 3, c);
    feed_fixed(t_seen, 3, d);
    return snprintf(out, n, SC_C9_FMT, a, b, c, hazard, d, when);
}

int scene_of(const char *cls, long seed)
{
    for (int i = 0; i < SC_NSCENES; i++)
        if (SC_SCENES[i].seed == seed && strcmp(SC_SCENES[i].cls, cls) == 0) return i + 1;
    return 0;
}

void scene_def(int no, const char **cls, long *seed)
{
    *cls = SC_SCENES[no - 1].cls;
    *seed = SC_SCENES[no - 1].seed;
}

static void scene_free(void)
{
    for (int i = 0; i < 4; i++) {
        free(VV[i].us);
        free(VV[i].tk);
        free(VV[i].got);
    }
    free(evs);
    free(next_adopt);
    free(adopt);
    memset(VV, 0, sizeof VV);
    evs = NULL;
    nev = cap_ev = 0;
    next_adopt = NULL;
    adopt = NULL;
    max_n = 0;
    k_seen_min = k_kill = k_restart = k_first = -1;
    show_end = slow_a = slow_b = 0;
    frame_no = 0;
}

int scene_begin(int no, const struct fs_scenario *s)
{
    scene_free();
    if (no < 1 || no > SC_NSCENES) return -1;
    scene_no = no;
    SD = &SC_SCENES[no - 1];
    if (strcmp(s->cls, SD->cls) != 0 || s->seed != SD->seed) {
        fprintf(stderr, "scene %d: the scenario is %s %ld, not the scene's %s %ld\n", no, s->cls, s->seed, SD->cls,
                SD->seed);
        return -1;
    }
    scn = *s;
    if (scn.nobjs < 1) {
        fprintf(stderr, "scene %d: the scenario has no object 0 (the hazard)\n", no);
        return -1;
    }
    s0 = scn.objs[0].x - 40.0;
    fprintf(stderr, "scene %d of %d: %s %ld, \"%s\"\n", scene_no, SC_NSCENES, SD->cls, SD->seed, SD->title);
    int n_ticks = scn.n_ticks;
    for (int i = 0; i < 4; i++) {
        struct veh *V = &VV[i];
        V->v = i;
        V->us = calloc((size_t)n_ticks, sizeof *V->us);
        V->tk = calloc((size_t)n_ticks + 1, sizeof *V->tk);
        V->got = calloc((size_t)n_ticks + 1, 1);
        if (!V->us || !V->tk || !V->got) {
            fprintf(stderr, "scene %d: out of memory\n", no);
            return -1;
        }
    }
    return 0;
}

static struct obs obs_of[4];

void *scene_observer(int vehicle)
{
    obs_of[vehicle] = (struct obs){&VV[vehicle], scn.n_ticks};
    return &obs_of[vehicle];
}

double (*scene_us(int vehicle))[2]
{
    return VV[vehicle].us;
}

struct fs_outcome *scene_out(int vehicle)
{
    return &VV[vehicle].out;
}

/* fs_rec: one record of the truth object (truth.h) into the record of its tick, as scene_observe() makes it from
   what fs_run_observe shows it: the same fields, with the loop's state from the loop's object (truth.h,
   fs_truth_loop) for the loop's own state (fs_hold, fs_rule, fs_fore), in the same expressions */
int scene_take(const struct fs_truth *r)
{
    if (r->vehicle < 0 || r->vehicle > 3 || strcmp(r->cls, SD->cls) != 0 || r->seed != SD->seed ||
        r->n_ticks != scn.n_ticks)
        return -1;
    struct veh *V = &VV[r->vehicle];
    int k = r->tick;
    if (k < 0 || k > scn.n_ticks || (!r->final && k == scn.n_ticks) || V->got[k] || V->fin.final) {
        V->bad = 1;
        return -1;
    }
    V->got[k] = 1;
    struct tick *T = &V->tk[k];
    T->front = r->front;
    T->epsi = r->x[X_EPSI];
    T->yf = r->x[X_EY] + FS_FRONT * fs_sin(r->x[X_EPSI]);
    T->vx = r->x[X_VX];
    T->s = r->x[X_S];
    T->ey = r->x[X_EY];
    T->has_next = r->has_next;
    T->next_rel_tick = r->has_next ? r->next_rel_tick : 0;
    if (r->nobjs > 0) {
        T->obj_started = r->obj_started;
        T->obj_exists = r->obj_started || !r->obj_appear;
        T->obj_x = r->obj_x;
        T->obj_y = r->obj_y;
        T->obj_speed = r->obj_started ? r->obj_speed : 0.0;
    }
    T->onc = r->has_onc ? r->onc_front : 0.0;
    T->u[0] = r->u[0];
    T->u[1] = r->u[1];
    if (r->final) {
        V->n = k;
        V->has_t_det = r->has_t_det;
        V->t_det = r->t_det;
        V->has_t_zone = r->has_t_zone;
        V->t_zone = r->t_zone;
        V->has_t_onset = r->has_t_onset;
        V->t_onset = r->t_onset;
        V->min_clear = r->min_clear;
        V->fin = *r;
        return 0;
    }
    V->us[k][0] = r->u[0];
    V->us[k][1] = r->u[1];
    /* the loop's own expressions: late as reflex_tick.c's stall, the watchdog as hold.h's */
    struct fs_hold h;
    memset(&h, 0, sizeof h);
    h.cmd[0] = r->hold_cmd[0];
    h.cmd[1] = r->hold_cmd[1];
    h.cmd_obs_t = r->cmd_obs_t;
    h.last_out_t = r->last_out_t;
    h.t_start = scn.phase;
    T->late = fs_hold_late(&h, r->t);
    T->wd = fs_hold_silent(&h, r->t);
    T->mode = r->mode;
    T->ncmd = r->ncmd;
    T->nreflex = r->nreflex;
    int rules = V->v == FS_VEH_LANE || V->v == FS_VEH_TTC_HAND;
    T->trig = rules ? r->braking : 0;
    int base = V->v == FS_VEH_FORESIGHT ? (T->late ? SRC_STOP : SRC_AI) : (T->wd ? SRC_STOP : SRC_AI);
    T->src[0] = T->src[1] = base;
    if (rules && r->braking) T->src[1] = SRC_RULE;
    if (V->v == FS_VEH_FORESIGHT) {
        int has = r->rx_model >= 0;
        T->rx = !has ? RX_NONE : r->t > r->rx_t_obs + FS_T_VALID ? RX_EXPIRED : T->late ? RX_UNUSED : RX_VALID;
        T->rx_tobs = has ? r->rx_t_obs : 0.0;
        T->rx_model = has ? r->rx_model : 0;
        switch (r->mode) {
        case FS_MODE_AI:
            T->src[0] = T->src[1] = SRC_AI;
            break;
        case FS_MODE_REFLEX:
            for (int c = 0; c < 2; c++) T->src[c] = r->u[c] != h.cmd[c] ? SRC_REFLEX : SRC_AI;
            break;
        case FS_MODE_BRAKE:
            T->src[1] = SRC_LOOP;
            break;
        case FS_MODE_STOP:
            T->src[0] = T->src[1] = SRC_STOP;
            break;
        default:                            /* FS_MODE_HOLD: the held command, or the stop when late */
            break;
        }
    }
    return 0;
}

/* run.c's _longest: the longest run of ticks with a[k] <= thr */
static int longest_run(double (*us)[2], int n, double thr)
{
    int best = 0, cur = 0;
    for (int k = 0; k < n; k++) {
        cur = us[k][1] <= thr ? cur + 1 : 0;
        if (cur > best) best = cur;
    }
    return best;
}

int scene_veh_complete(int vehicle)
{
    const struct veh *V = &VV[vehicle];
    if (!V->fin.final) return 0;
    for (int k = 0; k <= V->n; k++)
        if (!V->got[k]) return 0;
    return 1;
}

int scene_outcome_from_truth(int vehicle)
{
    struct veh *V = &VV[vehicle];
    const struct fs_truth *F = &V->fin;
    int n = V->n;
    if (V->bad || !scene_veh_complete(vehicle) || n < 1) {
        fprintf(stderr, "scene %d: the records of %s are not every tick's once and a final one\n", scene_no,
                FS_VEHICLE_NAMES[vehicle]);
        return -1;
    }
    /* run.c's outcome record, from the run's records */
    struct fs_outcome *o = &V->out;
    memset(o, 0, sizeof *o);
    o->n = n;
    o->end = F->end;
    o->t_end = F->end ? F->end_t : (double)n * FS_DT;
    o->impact = F->end ? F->end_impact : 0.0;
    o->hard_ms = longest_run(V->us, n, -5.0);
    o->brake3_ms = longest_run(V->us, n, -3.0);
    o->v_end = F->x[X_VX];
    o->digest = fs_run_digest(V->us, n, F->x);
    if (vehicle == FS_VEH_LANE || vehicle == FS_VEH_TTC_HAND) {
        o->has_trig = F->has_first_trig;
        o->trig = F->first_trig;
    }
    return 0;
}

int scene_veh_done(int i)
{
    struct veh *V = &VV[i];
    if (V->bad || V->n != V->out.n || V->n < 1) {
        fprintf(stderr, "scene %d: the run of %s failed\n", scene_no, FS_VEHICLE_NAMES[i]);
        return -1;
    }
    /* the state after the last step keeps the last tick's command, sources and states */
    struct tick *L = &V->tk[V->n], *P = &V->tk[V->n - 1];
    L->src[0] = P->src[0], L->src[1] = P->src[1], L->mode = P->mode, L->late = P->late, L->wd = P->wd;
    L->rx = P->rx, L->trig = P->trig;
    derive(V);
    if (V->n > max_n) max_n = V->n;
    if (V->has_hz && (k_seen_min < 0 || V->k0 < k_seen_min)) k_seen_min = V->k0;
    return 0;
}

int scene_write(FILE *out, int source, const char *ref_path, const char *equiv)
{
    char hx[FEED_HEX_LEN];
    int rc = 0;
    struct ref R[4];
    if (read_reference(ref_path, R) != 0) {
        perror(ref_path);
        return 2;
    }
    /* the AI's commands: the same ticks for the four (checked by the stream test, S9) */
    adopt = calloc((size_t)max_n + 2, 1);
    next_adopt = malloc(sizeof *next_adopt * ((size_t)max_n + 2));
    if (!adopt || !next_adopt) return 1;
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < VV[i].n; k++)
            if (VV[i].tk[k].ncmd) adopt[k] = 1;
    next_adopt[max_n + 1] = -1;
    for (int k = max_n; k >= 0; k--) next_adopt[k] = adopt[k + 1] ? k + 1 : next_adopt[k + 1];
    if (scn.has_kill) {
        k_kill = fs_first_tick_at(scn.t_kill);
        k_restart = fs_first_tick_at(scn.t_restart);
        for (int k = k_restart; k <= max_n && k_first < 0; k++)
            if (adopt[k]) k_first = k;
        if (k_first < 0) {
            fprintf(stderr, "scene %d: no command adopted after the restart\n", scene_no);
            return 1;
        }
    }

    /* the end frame: the first tick at which every vehicle has ended or has its front at 50 m or beyond */
    show_end = -1;
    for (int k = 0; k <= max_n && show_end < 0; k++) {
        int all = 1;
        for (int i = 0; i < 4 && all; i++)
            all = k >= VV[i].n || fpos(VV[i].tk[k].front) >= 50000;
        if (all) show_end = k;
    }
    /* the slow window (viewer/DESIGN.md 4.2) */
    int ka = -1, kb = -1;
    if (SD->slow_rule == SLOW_PHANTOM_V2)
        ka = kb = VV[FS_VEH_TTC_HAND].k_phantom;
    else if (SD->slow_rule == SLOW_KILL_SEEN)
        ka = k_kill, kb = k_seen_min;
    else
        ka = kb = k_seen_min;
    if (show_end < 0 || ka < 0 || kb < 0) {
        fprintf(stderr, "scene %d: no end frame or no slow window (show_end %d, %d, %d)\n", scene_no, show_end, ka, kb);
        return 1;
    }
    slow_a = ka - 100;
    slow_b = kb + 500;
    /* the running AI's next command, from its scheduler, is the next command adopted, except before a kill, which
       loses it, or when no command is adopted after the tick (every run ends first); then it is still to come
       (DESIGN.md 3.5). Anything else is a defect of this program. */
    int due_bad = 0;
    for (int k = 0; k <= show_end; k++) {
        if (ai_state(k) != AI_RUNNING) continue;
        int na = next_adopt[k] >= 0 ? next_adopt[k] - k : -1, d = due_running(k);
        int lost = scn.has_kill && k < k_kill && (next_adopt[k] < 0 || k_kill <= next_adopt[k]);
        if (!lost && na >= 0 ? d != na : !(d > 0 && (na < 0 || d < na))) due_bad++;
    }
    if (make_events() != 0) {
        fprintf(stderr, "scene %d: out of memory\n", scene_no);
        return 1;
    }

    /* the stream */
    feed_reset();
    feed_open(out);
    write_scene_line(source);
    int e = 0, nframes = 0;
    unsigned char *has_ev = calloc((size_t)max_n + 2, 1);
    if (!has_ev) return 1;
    for (int j = 0; j < nev; j++)
        if (evs[j].tick <= max_n + 1) has_ev[evs[j].tick] = 1;
    for (int k = 0; k <= show_end; k++) {
        if (k % 5 != 0 && !has_ev[k]) continue;
        while (e < nev && evs[e].tick == k) write_event(&evs[e++]);
        write_frame(k, 0, has_ev[k]);
        nframes++;
    }
    write_frame(show_end, 1, 0);
    nframes++;
    while (e < nev) write_event(&evs[e++]);
    free(has_ev);

    /* the transcript: what was recorded, and its checks against the reference and fs_equiv */
    fprintf(stderr, "  window: s0 %.3f m (object 0 at 40 m); end frame at tick %d; slow ticks %d to %d\n", s0,
            show_end, slow_a, slow_b);
    if (scn.has_kill)
        fprintf(stderr, "  the AI: killed at tick %d, restart tick %d, first command again at tick %d\n", k_kill,
                k_restart, k_first);
    fprintf(stderr, "  %d frames, %d events, %ld lines refused by the writer%s%s\n", nframes, nev, feed_errors(),
            feed_errors() ? ": " : "", feed_errors() ? feed_last_error() : "");
    if (feed_errors()) rc = 1;
    if (due_bad) {
        fprintf(stderr, "  FAILED: at %d ticks the running AI's next command is not the next one adopted\n", due_bad);
        rc = 1;
    }
    for (int i = 0; i < 4; i++) {
        const struct veh *V = &VV[i];
        const struct fs_outcome *o = &V->out;
        const struct ref *x = &R[i];
        char te[FEED_HEX_LEN], im[FEED_HEX_LEN], ve[FEED_HEX_LEN];
        feed_float_hex(o->t_end, te);
        feed_float_hex(o->impact, im);
        feed_float_hex(o->v_end, ve);
        int same = x->found && strcmp(FS_END_NAMES[o->end], x->end) == 0 && strcmp(te, x->t_end) == 0;
        double xi = strtod(x->impact, NULL);
        same = same && (o->end == FS_END_NONE || fabs(o->impact - xi) <= 0.01);
        if (SD->benign) same = same && (o->hard_ms >= 20) == (x->hard >= 20) && (o->brake3_ms >= 20) == (x->b3 >= 20);
        int exact = same && strcmp(im, x->impact) == 0 && strcmp(ve, x->v_end) == 0 && o->hard_ms == x->hard &&
                    o->brake3_ms == x->b3;
        unsigned long long dg = 0;
        int eq = equiv ? equiv_digest(equiv, i, &dg) : 0;
        int dsame = eq == 1 && dg == (unsigned long long)o->digest;
        snprintf(hx, sizeof hx, "%016llx", (unsigned long long)o->digest);
        fprintf(stderr, "  %-15s %-7s %-12s react %s; %s; digest %s; reference: %s%s; fs_equiv: %s\n",
                FS_VEHICLE_NAMES[i], FS_END_NAMES[o->end], V->word, V->k_react >= 0 ? "yes" : "none", V->detail, hx,
                same ? "same" : "DIFF", same && !exact ? " (not every field bit for bit)" : "",
                !equiv ? "not compared" : eq == 0 ? "NOT LISTED" : eq < 0 ? "DIFF there" : dsame ? "same digest" :
                                                                                               "DIGEST DIFFERS");
        if (!same || (equiv && !dsame)) rc = 1;
    }
    if (fflush(out) != 0 || ferror(out)) {
        fprintf(stderr, "  FAILED: the stream could not be written\n");
        rc = 1;
    }
    fprintf(stderr, "  %s\n", rc == 0 ? "recorded" : "FAILED: this recording is not to be used");
    return rc;
}
