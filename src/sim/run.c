/*
 * The closed loop on the host (fs/run.py at dce0abc, with the AI's timing of fs_sched.h).
 */
#include "run.h"

#include <stdlib.h>
#include <string.h>

#include "digest.h"
#include "foresee.h"
#include "fs_sched.h"
#include "hold.h"
#include "net.h"
#include "reflex_tick.h"
#include "rules.h"

const char *const FS_VEHICLE_NAMES[FS_NVEH] = {"normal", "brake-lane", "brake-ttc-hand", "foresight"};

int fs_vehicle_index(const char *name)
{
    for (int i = 0; i < FS_NVEH; i++)
        if (strcmp(name, FS_VEHICLE_NAMES[i]) == 0) return i;
    return -1;
}

/* foresight's AI: its memory, made once per process */
static struct fs_foresee *fore_ai;
static int fore_threads = 1;

void fs_run_ai_threads(int threads)
{
    fore_threads = threads;
}

/* The AI's command: the network on the cycle's observation (Driver.cycle) */
static void ai_command(const struct fs_meas *m, double t_obs, struct fs_cmd_pub *p)
{
    fs_net(m->obs, p->u);
    p->t_obs = t_obs;
    p->kappa = m->obs[O_KAPPA];
    p->mu = m->obs[O_MU];
    p->epsi = m->obs[O_EPSI];
    p->ey = m->obs[O_EY];
}

uint64_t fs_run_digest(double (*us)[2], int n, const double x[NX])
{
    uint64_t h = FS_DIGEST_INIT;
    for (int k = 0; k < n; k++) h = fs_digest_update(h, us[k], sizeof us[k]);
    return fs_digest_update(h, x, sizeof(double) * NX);
}

/* _longest: the longest run of ticks with a[k] <= thr */
static int longest(double (*us)[2], int n, double thr)
{
    int best = 0, cur = 0;
    for (int k = 0; k < n; k++) {
        cur = us[k][1] <= thr ? cur + 1 : 0;
        if (cur > best) best = cur;
    }
    return best;
}

#define NPEND 8
#define NRX 4

/* what an AI has computed and not yet released: a command, or (foresight) a reflex in rx[ri] */
struct pend {
    double t_rel;
    int kind, ri;
    struct fs_cmd_pub pub;
};

/* self.pending.append(e); self.pending.sort(key=lambda e: e[0]): after every entry due no later */
static int pend_add(struct pend *pend, int *npend, const struct pend *e)
{
    int i = *npend;
    if (i >= NPEND) return -1;
    while (i > 0 && pend[i - 1].t_rel > e->t_rel) {
        pend[i] = pend[i - 1];
        i--;
    }
    pend[i] = *e;
    (*npend)++;
    return 0;
}

int fs_run(const struct fs_scenario *scn, int vehicle, struct fs_outcome *out, double (*us)[2])
{
    return fs_run_modes(scn, vehicle, out, us, NULL);
}

int fs_run_modes(const struct fs_scenario *scn, int vehicle, struct fs_outcome *out, double (*us)[2],
                 unsigned char *modes)
{
    return fs_run_observe(scn, vehicle, out, us, modes, NULL, NULL);
}

/* The observer (viewer/DESIGN.md 6.3, 7) changes no expression of the loop: it is given the loop's state
   through new locals (what was adopted at the tick, foresight's mode) and a call that is skipped when fn is
   NULL; it gets const pointers only. E2 (scripts/equiv_host.sh) gives the same 1,204 digests with it. */
int fs_run_observe(const struct fs_scenario *scn, int vehicle, struct fs_outcome *out, double (*us)[2],
                   unsigned char *modes, fs_tick_fn fn, void *ctx)
{
    int n_ticks = scn->n_ticks, fore = vehicle == FS_VEH_FORESIGHT;
    if (fore && !fore_ai && !(fore_ai = fs_foresee_new(fore_threads))) return -1;
    struct fs_world *w = malloc(sizeof *w);
    struct fs_rule *rule = malloc(sizeof *rule);
    struct fs_fore *loop = fore ? malloc(sizeof *loop) : NULL;
    struct fs_reflex *rx = fore ? malloc(sizeof *rx * NRX) : NULL;
    double *logs = malloc(sizeof(double) * 4 * (size_t)n_ticks);
    double (*u_all)[2] = us ? us : malloc(sizeof(double) * 2 * (size_t)n_ticks);
    int rc = 0;
    if (!w || !rule || !logs || !u_all || (fore && (!loop || !rx))) {
        rc = -1;
        goto done;
    }
    struct fs_hold hold;
    struct fs_meas m;
    struct pend pend[NPEND];
    int npend = 0, k = 0, rx_used = -1;
    double next_cycle = scn->phase;
    int k_kill = scn->has_kill ? fs_first_tick_at(scn->t_kill) : n_ticks + 1;

    memset(out, 0, sizeof *out);
    fs_world_init(w, scn);
    fs_hold_init(&hold, scn);
    if (vehicle == FS_VEH_LANE || vehicle == FS_VEH_TTC_HAND)
        fs_rule_init(rule, vehicle == FS_VEH_LANE ? FS_RULE_LANE : FS_RULE_TTC_HAND, n_ticks, logs,
                     logs + n_ticks, logs + 2 * n_ticks, logs + 3 * n_ticks);
    if (fore) fs_fore_init(loop, n_ticks, logs, logs + n_ticks);
    for (k = 0; k < n_ticks; k++) {
        double t = fs_tick_time(k), u[2];
        int obs_ncmd = 0, obs_nreflex = 0, obs_mode = -1;          /* for the observer only */
        fs_world_sense(w, &m);
        /* the AI (PLAN.md 4.2, fs_sched.h): killed at the first tick at or after the kill time, it loses what
           it has not released and starts no cycle until the restart time */
        if (k == k_kill) npend = 0;
        while (fs_cycle_due(t, next_cycle)) {
            int dead = scn->has_kill && k >= k_kill && next_cycle < scn->t_restart;
            if (!dead) {
                struct pend e;
                memset(&e, 0, sizeof e);
                e.t_rel = next_cycle + FS_L;
                ai_command(&m, next_cycle, &e.pub);
                if (pend_add(pend, &npend, &e) != 0) {
                    rc = -1;
                    goto done;
                }
                if (fore) {
                    /* Foresight3.cycle: sched = [(0.0, self.cmd)] + [(ta - t, u) for the commands pending];
                       R = fit_reflex(...); self.pending.append((t + LF, 'reflex', R)) */
                    struct fs_cycle_in in;
                    memset(&in, 0, sizeof in);
                    in.t_obs = next_cycle;
                    memcpy(in.o0, m.obs, sizeof in.o0);
                    in.s_abs = m.s;
                    in.has_ay = 1;
                    in.ay_meas = m.ay;
                    in.sched[0].tau = 0.0;
                    in.sched[0].u[0] = hold.cmd[0];
                    in.sched[0].u[1] = hold.cmd[1];
                    in.nsched = 1;
                    for (int i = 0; i < npend && in.nsched < FS_MAX_SCHED; i++) {
                        if (pend[i].kind != 0) continue;
                        in.sched[in.nsched].tau = pend[i].t_rel - next_cycle;
                        in.sched[in.nsched].u[0] = pend[i].pub.u[0];
                        in.sched[in.nsched].u[1] = pend[i].pub.u[1];
                        in.nsched++;
                    }
                    in.stall_slots = fs_stall_slots(scn->has_kill);
                    in.nboxes = scn->nboxes;
                    in.boxes = (const double (*)[4])scn->boxes;
                    /* a buffer that neither the loop nor a pending entry holds */
                    int ri = -1;
                    for (int b = 0; b < NRX && ri < 0; b++) {
                        int busy = b == rx_used;
                        for (int i = 0; i < npend; i++) busy |= pend[i].kind == 1 && pend[i].ri == b;
                        if (!busy) ri = b;
                    }
                    if (ri < 0 || fs_fit_reflex(fore_ai, &in, &rx[ri]) != 0) {
                        rc = -1;
                        goto done;
                    }
                    memset(&e, 0, sizeof e);
                    e.t_rel = next_cycle + FS_LF;
                    e.kind = 1;
                    e.ri = ri;
                    if (pend_add(pend, &npend, &e) != 0) {
                        rc = -1;
                        goto done;
                    }
                }
            }
            next_cycle += FS_P;
        }
        /* the loop: adopt what is released in this tick, then the vehicle's command */
        while (npend > 0 && fs_release_due(pend[0].t_rel, t)) {
            if (pend[0].kind == 0) {
                /* a command that is not usable (fs_cmd_ok, decision 61) counts as no command */
                obs_ncmd += fs_hold_adopt(&hold, t, &pend[0].pub);
            } else {
                rx_used = pend[0].ri;
                fs_fore_adopt(loop, &rx[rx_used]);
                if (out->nreflex == 0 || rx[rx_used].n < out->rows_min) out->rows_min = rx[rx_used].n;
                if (out->nreflex == 0 || rx[rx_used].n > out->rows_max) out->rows_max = rx[rx_used].n;
                out->nreflex++;
                out->nmodel += rx[rx_used].has_model;
                obs_nreflex++;
            }
            memmove(&pend[0], &pend[1], sizeof pend[0] * (size_t)(npend - 1));
            npend--;
        }
        if (vehicle == FS_VEH_NORMAL) {
            fs_normal_fast(&hold, t, &m.fast, u);
        } else if (fore) {
            int mode = fs_fore_fast(loop, &hold, t, &m.fast, u);
            if (mode >= 0 && mode < 6) out->modes[mode]++;
            if (modes) modes[k] = (unsigned char)mode;
            obs_mode = mode;
        } else {
            int before = rule->has_trig;
            fs_rule_fast(rule, &hold, t, &m.fast, u);
            if (!before && rule->has_trig && out->ntrig < FS_MAX_EVENTS) out->trig_k[out->ntrig++] = k;
            if (before && !rule->has_trig && out->nrel < FS_MAX_EVENTS) out->rel_k[out->nrel++] = k;
        }
        u_all[k][0] = u[0];
        u_all[k][1] = u[1];
        if (fn) {
            struct fs_tick_view v;
            v.k = k;
            v.final = 0;
            v.t = t;
            v.w = w;
            v.m = &m;
            v.hold = &hold;
            v.rule = vehicle == FS_VEH_LANE || vehicle == FS_VEH_TTC_HAND ? rule : NULL;
            v.loop = fore ? loop : NULL;
            v.mode = obs_mode;
            v.u[0] = u[0];
            v.u[1] = u[1];
            v.dead = scn->has_kill && k >= k_kill && t < scn->t_restart;
            v.ncmd = obs_ncmd;
            v.nreflex = obs_nreflex;
            v.has_next = npend > 0;
            v.next_rel = npend > 0 ? pend[0].t_rel : 0.0;
            fn(&v, ctx);
        }
        fs_world_step(w, u);
        if (w->end) break;
    }
    int n = k < n_ticks ? k + 1 : n_ticks;
    out->n = n;
    out->end = w->end;
    out->t_end = w->end ? w->end_t : (double)n * FS_DT;
    out->impact = w->end ? w->end_impact : 0.0;
    out->hard_ms = longest(u_all, n, -5.0);
    out->brake3_ms = longest(u_all, n, -3.0);
    out->v_end = w->x[X_VX];
    out->digest = fs_run_digest(u_all, n, w->x);
    if (vehicle == FS_VEH_LANE || vehicle == FS_VEH_TTC_HAND) {
        out->has_trig = rule->has_first_trig;
        out->trig = rule->first_trig;
    }
    if (fn) {
        struct fs_tick_view v;
        v.k = n;
        v.final = 1;
        v.t = w->t;
        v.w = w;
        v.m = NULL;
        v.hold = &hold;
        v.rule = vehicle == FS_VEH_LANE || vehicle == FS_VEH_TTC_HAND ? rule : NULL;
        v.loop = fore ? loop : NULL;
        v.mode = -1;
        v.u[0] = u_all[n - 1][0];
        v.u[1] = u_all[n - 1][1];
        v.dead = 0;
        v.ncmd = v.nreflex = 0;
        v.has_next = npend > 0;
        v.next_rel = npend > 0 ? pend[0].t_rel : 0.0;
        fn(&v, ctx);
    }
done:
    free(w), free(rule), free(logs), free(loop), free(rx);
    if (!us) free(u_all);
    return rc;
}
