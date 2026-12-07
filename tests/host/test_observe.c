/*
 * The observer of the host closed loop (fs_run_observe, src/sim/run.c; viewer/DESIGN.md 6.3 and 7): an
 * observer that only counts and looks changes no computed bit, and it is shown what the run did.
 *
 * For each run below, once without an observer (fs_run_modes) and once with one:
 *   - the same outcome, field for field and bit for bit (digest, end, t_end, impact, hard braking, the
 *     rule's triggers, foresight's modes and reflexes), the same applied commands and modes;
 *   - the observer is called at ticks 0, 1, ..., n - 1, then once more after the loop (k = n, final);
 *   - each tick's view holds the command applied at that tick, the tick's time k * DT, the world before
 *     the step, and the vehicle's own state (the rule for the brake rules, the loop for foresight);
 *     the digest rebuilt from the views (each tick's command, then the final world) equals the run's;
 *   - adoptions: a tick that adopts a command has the held command's adoption time equal to the tick's
 *     time; nothing still pending is due; foresight's reflexes adopted add up to the run's count;
 *   - the AI's death (class kill): dead exactly from the kill's tick until the restart time, and nothing
 *     adopted while dead.
 *
 *   test_observe SCENARIOS        (tests/data/scenarios-equiv.txt)
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "digest.h"
#include "fs_sched.h"
#include "hold.h"
#include "reflex_tick.h"
#include "rules.h"
#include "run.h"
#include "test.h"

struct seen {
    int cap, calls, ticks, finals, order_ok, final_k, final_mode, final_end, final_m_null;
    int u_same, t_same, w_t_ok, m_ok, state_ok, mode_same, adopt_ok, pend_ok, dead_ok, dead_adopt, ndead;
    int ncmd, nreflex;
    double final_u[2];
    uint64_t digest;
    /* what the test compares the views with */
    const struct fs_scenario *scn;
    int vehicle, k_kill;
    double (*us)[2];
    unsigned char *modes;
};

static void count(const struct fs_tick_view *v, void *ctx)
{
    struct seen *s = ctx;
    s->calls++;
    if (v->final) {
        s->finals++;
        s->final_k = v->k;
        s->final_mode = v->mode;
        s->final_end = v->w ? v->w->end : -1;
        s->final_m_null = v->m == NULL;
        s->final_u[0] = v->u[0];
        s->final_u[1] = v->u[1];
        if (v->w) s->digest = fs_digest_update(s->digest, v->w->x, sizeof(double) * NX);
        return;
    }
    if (v->k != s->ticks || s->finals) s->order_ok = 0;
    s->ticks++;
    s->digest = fs_digest_update(s->digest, v->u, sizeof v->u);
    if (v->k < 0 || v->k >= s->cap) return;
    int k = v->k;
    if (memcmp(v->u, s->us[k], sizeof v->u) != 0) s->u_same = 0;
    if (v->t != fs_tick_time(k)) s->t_same = 0;
    if (!v->w || fabs(v->w->t - v->t) > 1e-6) s->w_t_ok = 0;
    if (!v->m || !v->hold) s->m_ok = 0;
    int rule = s->vehicle == FS_VEH_LANE || s->vehicle == FS_VEH_TTC_HAND, fore = s->vehicle == FS_VEH_FORESIGHT;
    if ((v->rule != NULL) != rule || (v->loop != NULL) != fore) s->state_ok = 0;
    if (fore ? v->mode != (int)s->modes[k] : v->mode != -1) s->mode_same = 0;
    if (v->hold && (v->ncmd > 0 ? v->hold->last_out_t != v->t : v->hold->last_out_t >= v->t && v->k > 0))
        s->adopt_ok = 0;
    if (v->has_next && fs_release_due(v->next_rel, v->t)) s->pend_ok = 0;
    int dead = s->scn->has_kill && k >= s->k_kill && v->t < s->scn->t_restart;
    if (v->dead != dead) s->dead_ok = 0;
    if (dead) {
        s->ndead++;
        if (v->ncmd || v->nreflex) s->dead_adopt = 1;
    }
    s->ncmd += v->ncmd;
    s->nreflex += v->nreflex;
}

static int same_outcome(const struct fs_outcome *a, const struct fs_outcome *b)
{
    return a->end == b->end && memcmp(&a->t_end, &b->t_end, sizeof a->t_end) == 0 &&
           memcmp(&a->impact, &b->impact, sizeof a->impact) == 0 && a->hard_ms == b->hard_ms &&
           a->brake3_ms == b->brake3_ms && a->has_trig == b->has_trig &&
           memcmp(&a->trig, &b->trig, sizeof a->trig) == 0 && memcmp(&a->v_end, &b->v_end, sizeof a->v_end) == 0 &&
           a->n == b->n && a->ntrig == b->ntrig && a->nrel == b->nrel &&
           memcmp(a->trig_k, b->trig_k, sizeof a->trig_k) == 0 && memcmp(a->rel_k, b->rel_k, sizeof a->rel_k) == 0 &&
           a->digest == b->digest && memcmp(a->modes, b->modes, sizeof a->modes) == 0 && a->nreflex == b->nreflex &&
           a->nmodel == b->nmodel;
}

static void one(const struct fs_scenario *scn, int v)
{
    int n_ticks = scn->n_ticks;
    double (*ua)[2] = calloc((size_t)n_ticks, sizeof *ua), (*ub)[2] = calloc((size_t)n_ticks, sizeof *ub);
    unsigned char *ma = calloc((size_t)n_ticks, 1), *mb = calloc((size_t)n_ticks, 1);
    struct fs_outcome a, b;
    struct seen s;
    snprintf(t_context, sizeof t_context, "%s %ld %s", scn->cls, scn->seed, FS_VEHICLE_NAMES[v]);
    T_CHECK(ua && ub && ma && mb);
    if (!ua || !ub || !ma || !mb) goto out;
    memset(&s, 0, sizeof s);
    s.cap = n_ticks;
    s.order_ok = s.u_same = s.t_same = s.w_t_ok = s.m_ok = s.state_ok = s.mode_same = s.adopt_ok = s.pend_ok =
        s.dead_ok = 1;
    s.final_k = -1;
    s.digest = FS_DIGEST_INIT;
    s.scn = scn;
    s.vehicle = v;
    s.k_kill = scn->has_kill ? fs_first_tick_at(scn->t_kill) : n_ticks + 1;
    s.us = ua;
    s.modes = ma;

    T_CHECK(fs_run_modes(scn, v, &a, ua, ma) == 0);
    T_CHECK(fs_run_observe(scn, v, &b, ub, mb, count, &s) == 0);
    /* the observer changes nothing */
    T_CHECK(same_outcome(&a, &b));
    T_CHECK(a.digest == b.digest);
    T_CHECK(memcmp(ua, ub, sizeof *ua * (size_t)n_ticks) == 0);
    T_CHECK(memcmp(ma, mb, (size_t)n_ticks) == 0);
    /* and is shown every tick, in order, then the end */
    T_CHECK(s.calls == a.n + 1);
    T_CHECK(s.ticks == a.n);
    T_CHECK(s.finals == 1);
    T_CHECK(s.order_ok);
    T_CHECK(s.final_k == a.n);
    T_CHECK(s.final_mode == -1);
    T_CHECK(s.final_m_null);
    T_CHECK(s.final_end == a.end);
    T_CHECK(a.n > 0 && memcmp(s.final_u, ua[a.n - 1], sizeof s.final_u) == 0);
    T_CHECK(s.digest == a.digest);
    T_CHECK(s.u_same);
    T_CHECK(s.t_same);
    T_CHECK(s.w_t_ok);
    T_CHECK(s.m_ok);
    T_CHECK(s.state_ok);
    T_CHECK(s.mode_same);
    T_CHECK(s.adopt_ok);
    T_CHECK(s.pend_ok);
    T_CHECK(s.ncmd > 0);
    T_CHECK(v == FS_VEH_FORESIGHT ? s.nreflex == a.nreflex && s.nreflex > 0 : s.nreflex == 0);
    T_CHECK(s.dead_ok);
    T_CHECK(!s.dead_adopt);
    T_CHECK(scn->has_kill ? s.ndead > 0 : s.ndead == 0);
out:
    free(ua), free(ub), free(ma), free(mb);
    t_context[0] = '\0';
}

int main(int argc, char **argv)
{
    static const struct {
        const char *cls;
        long seed;
        int vehicles[FS_NVEH];
    } RUNS[] = {
        {"kill", 3050013, {1, 1, 1, 1}},          /* the AI's death; foresight's loop and reflexes */
        {"child", 3000161, {1, 1, 1, 0}},         /* the rules trigger and release; an oncoming car */
        {"benign", 3060003, {1, 0, 1, 0}},        /* the jumpy rule's phantom braking */
        {"object", 3010008, {0, 1, 1, 0}},        /* an object that appears */
    };
    static struct fs_scenario scn;
    char err[256];
    if (argc != 2) {
        fprintf(stderr, "usage: test_observe SCENARIOS\n");
        return 2;
    }
    for (size_t i = 0; i < sizeof RUNS / sizeof RUNS[0]; i++) {
        int r = fs_scenario_find(argv[1], RUNS[i].cls, RUNS[i].seed, &scn, err, sizeof err);
        if (r != 1) {
            fprintf(stderr, "%s %ld: %s\n", RUNS[i].cls, RUNS[i].seed, r == 0 ? "not in the file" : err);
            return 2;
        }
        for (int v = 0; v < FS_NVEH; v++)
            if (RUNS[i].vehicles[v]) one(&scn, v);
    }
    return t_report("test_observe");
}
