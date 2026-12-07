/*
 * Foresight's 1 kHz loop, ported from fs/reflex.py at dce0abc (Foresight3._fast, Foresight3._at_log,
 * Foresight3._no_hazard, History) for one vehicle. The comments quote the reference. The reference's
 * event records and its agreement measurement (the network run on live perception, never used by the
 * loop) are left out; what decides the command is kept: whether a hazard event is open and whether it
 * has left the envelope.
 */
#include "reflex_tick.h"

#include <math.h>
#include <string.h>

#include "fs_num.h"
#include "hazard.h"

/* int(round(x)) (half to even), kept within +-1e6 */
static int round_index(double x)
{
    double r = fs_round_even(x);
    if (!(r > -1e6)) return -1000000;
    if (r > 1e6) return 1000000;
    return (int)r;
}

void fs_fore_init(struct fs_fore *F, int cap, double *s_log, double *psi_log)
{
    memset(F, 0, sizeof *F);
    F->cap = cap;
    F->s_log = s_log;
    F->psi_log = psi_log;
    F->last_hz = -INFINITY;
    /* self.zr_prev = np.full(ZN, RMAX); counters and rho_ema zero */
    for (int z = 0; z < FS_ZN; z++) F->zr_prev[z] = FS_RMAX;
}

void fs_fore_adopt(struct fs_fore *F, const struct fs_reflex *R)
{
    F->R = R;
}

/* History.new_segment: a hazard unseen for GAP_T, or whose nearest point or edge jumps, starts over */
static int new_segment(const struct fs_history *h, double t, double x, double ylo)
{
    return !h->has_last || t - h->last_t >= FS_GAP_T - 1e-9 || fs_abs(x - h->last_x) > FS_JUMP_X ||
           fs_abs(ylo - h->last_ylo) > FS_JUMP_Y;
}

/* History.push */
static void hist_push(struct fs_history *h, double t, int has, double x, double ylo, double yhi, double rho)
{
    if (has) {
        if (new_segment(h, t, x, ylo)) h->n = 0;
        h->has_last = 1;
        h->last_t = t;
        h->last_x = x;
        h->last_ylo = ylo;
    }
    if (h->n == FS_HIST_CAP) {                  /* never at 1 ms ticks (at most 52 before the pops) */
        h->head = (h->head + 1) % FS_HIST_CAP;
        h->n--;
    }
    struct fs_hist_ent *e = &h->e[(h->head + h->n) % FS_HIST_CAP];
    e->t = t;
    e->has = has;
    e->x = x;
    e->ylo = ylo;
    e->yhi = yhi;
    e->rho = rho;
    h->n++;
    /* while self.buf and t - self.buf[0][0] > HIST_T + 1e-9: self.buf.pop(0) */
    while (h->n > 0 && t - h->e[h->head].t > FS_HIST_T + 1e-9) {
        h->head = (h->head + 1) % FS_HIST_CAP;
        h->n--;
    }
}

/* History.feats: rho50, dylo, dyhi, dx (from the oldest entry with a hazard; rho50 its np.mean) */
static void hist_feats(const struct fs_history *h, double x, double ylo, double yhi, double rho, double *rho50,
                       double *dylo, double *dyhi, double *dx)
{
    double r[FS_HIST_CAP];
    int m = 0;
    const struct fs_hist_ent *o = NULL;
    for (int i = 0; i < h->n; i++) {
        const struct fs_hist_ent *e = &h->e[(h->head + i) % FS_HIST_CAP];
        if (!e->has) continue;
        if (!o) o = e;
        r[m++] = e->rho;
    }
    if (o) {
        *dylo = ylo - o->ylo;
        *dyhi = yhi - o->yhi;
        *dx = x - o->x;
        *rho50 = np_sum(r, (size_t)m, 1) / (double)m;
    } else {
        *dylo = *dyhi = *dx = 0.0;
        *rho50 = rho;
    }
}

/* Foresight3._no_hazard: a hazard gone for 50 ms ends its event */
static void no_hazard(struct fs_fore *F, double t)
{
    if (F->has_event && t - F->last_hz >= 0.05) {
        F->has_event = 0;
        F->has_t_first = 0;
    }
    hist_push(&F->hist, t, 0, 0.0, 0.0, 0.0, 0.0);
}

/* Foresight3._at_log: the log at the tick of time t, or cur */
static double at_log(const double *log, int nlog, double t, double cur)
{
    int k = round_index(t / 0.001);
    return k >= 0 && k < nlog ? log[k] : cur;
}

static int fast_tick(struct fs_fore *F, const struct fs_hold *hold, double t, const struct fs_fast *f, double u[2])
{
    double uh[2], thr[FS_ZN], zr[FS_ZN];
    unsigned char dev[FS_ZN];
    int any = 0;
    F->s_cum += f->vw * 0.001;
    F->psi_cum += f->r * 0.001;
    if (F->nlog < F->cap) {
        F->s_log[F->nlog] = F->s_cum;
        F->psi_log[F->nlog] = F->psi_cum;
        F->nlog++;
    }
    /* the AI is late: no command for 150 ms since its last one, or since its first cycle before its first command
       (hold.h; the second beyond the reference, decision 62) */
    int stall = fs_hold_late(hold, t);
    if (stall) {
        double kappa, mu;
        fs_hold_road(hold, &kappa, &mu);
        fs_cstop_law(f->vw, f->r, kappa, uh);
    } else {
        uh[0] = hold->cmd[0];
        uh[1] = hold->cmd[1];
    }
    const struct fs_reflex *R = F->R;
    int mode;
    if (!R || t > R->t_obs + FS_T_VALID) {
        memset(F->devcnt, 0, sizeof F->devcnt);
        memset(F->abovecnt, 0, sizeof F->abovecnt);
        no_hazard(F, t);
        mode = stall ? FS_MODE_STOP : FS_MODE_AI;
        goto hold_cmd;
    }
    double tau = t - R->t_obs;
    double s_dr = F->s_cum - at_log(F->s_log, F->nlog, R->t_obs, 0.0);
    double psi_dr = F->psi_cum - at_log(F->psi_log, F->nlog, R->t_obs, 0.0);
    /* j = min(int(round(tau / STEP)), len(R.psi_plan) - 1) */
    int j = round_index(tau / FS_STEP);
    if (j > R->n - 1) j = R->n - 1;
    if (j < 0) j = j + R->n < 0 ? 0 : j + R->n;
    double dpsi = psi_dr - R->psi_plan[j];
    fs_rx_thr(R, s_dr, tau, dpsi, thr);
    for (int z = 0; z < FS_ZN; z++) {
        /* a zone deviates after DEV_N ticks below its threshold, and stops after DEV_OFF above it */
        int below = f->zr[z] < thr[z];
        int dc = F->devcnt[z];
        if (below) dc = dc + 1 < FS_DEV_N ? dc + 1 : FS_DEV_N;
        F->abovecnt[z] = below ? 0 : F->abovecnt[z] + 1;
        if (F->abovecnt[z] >= FS_DEV_OFF) dc = 0;
        if (!below && dc < FS_DEV_N) dc = 0;
        F->devcnt[z] = dc;
        int d = dc >= FS_DEV_N;
        /* ... or a return that moves on its own, not where the oncoming car is expected */
        double rho_z = f->zv[z] + f->vw * FS_COS_C[z];
        int jump = fs_abs(f->zr[z] - F->zr_prev[z]) > 0.5;
        F->rho_ema[z] = jump ? rho_z : F->rho_ema[z] + FS_MOV_K * (rho_z - F->rho_ema[z]);
        F->zr_prev[z] = f->zr[z];
        int mnow = fs_abs(F->rho_ema[z]) > FS_MOV_THR && f->zr[z] < FS_DEV_RMAX;
        if (R->has_ov) mnow = mnow && F->rho_ema[z] > -FS_MOV_ONC * R->ov;
        /* movcnt = where(mnow, movcnt + 1, where(movcnt >= MOV_N, movcnt + 0, 0)); movoff; reset after DEV_OFF */
        F->movcnt[z] = mnow ? F->movcnt[z] + 1 : (F->movcnt[z] >= FS_MOV_N ? F->movcnt[z] : 0);
        F->movoff[z] = mnow ? 0 : F->movoff[z] + 1;
        if (F->movoff[z] >= FS_DEV_OFF) F->movcnt[z] = 0;
        d = d || F->movcnt[z] >= FS_MOV_N;
        dev[z] = (unsigned char)d;
        any |= d;
        zr[z] = d ? f->zr[z] : FS_RMAX;
    }
    if (!any) {
        no_hazard(F, t);
        mode = stall ? FS_MODE_STOP : FS_MODE_AI;
        goto hold_cmd;
    }
    struct fs_snap sn;
    fs_snap(zr, f->zv, f->vw, dev, &sn);
    double x = sn.x, ylo = sn.ylo, yhi = sn.yhi, rho = sn.rho, nz = sn.fnz;
    if (sn.nz > F->max_nz) F->max_nz = sn.nz;
    /* yc_lo, yc_hi = c_r * SIN_C[c_lo], c_r * SIN_C[c_hi] (the outer zones' centres) */
    double yc_lo = sn.r0 * FS_SIN_C[sn.lo], yc_hi = sn.r0 * FS_SIN_C[sn.hi];
    if (!F->has_t_first || new_segment(&F->hist, t, x, ylo)) {
        F->has_t_first = 1;
        F->t_first = t;
    }
    F->last_hz = t;
    hist_push(&F->hist, t, 1, x, ylo, yhi, rho);
    double rho50, dylo, dyhi, dx;
    hist_feats(&F->hist, x, ylo, yhi, rho, &rho50, &dylo, &dyhi, &dx);
    if (!F->has_event) {
        F->has_event = 1;
        F->ev_left = 0;
    }
    const double z[FS_NF] = {x, ylo, yhi, rho, rho50, dylo, dyhi, dx, nz};
    /* in the path: the hazard's lateral extent, turned into the lane, overlaps the corridor */
    double psi_l = R->epsi_plan[j] + dpsi;
    double yl = yc_lo + (FS_FRONT + x) * psi_l, yh = yc_hi + (FS_FRONT + x) * psi_l;
    int inpath = yl <= FS_X_W_PATH && yh >= -FS_X_W_PATH;
    int ins = !stall && R->has_model && fs_rx_inside(R, z);
    F->incnt = ins ? F->incnt + 1 : 0;
    if (ins && (!F->ev_left || F->incnt >= FS_ENV_BACK)) {
        double d[2];
        fs_rx_eval(R, z, d);
        /* the reflex steers, and brakes harder than the AI's command only for a hazard in the path */
        double a = inpath ? py_min(uh[1] + d[1], uh[1]) : uh[1];
        u[0] = np_clip(uh[0] + d[0], -0.5, 0.5);
        u[1] = np_clip(a, -10.0, 2.0);
        return FS_MODE_REFLEX;
    }
    if (!stall && R->has_model) {
        F->out_env++;
        if (!ins) F->ev_left = 1;
    }
    if (!inpath || (R->has_model && !stall && fs_rx_is_known(R, s_dr, tau, x, ylo, yhi))) {
        mode = FS_MODE_HOLD;
        goto hold_cmd;
    }
    u[0] = uh[0];
    u[1] = -10.0;
    return FS_MODE_BRAKE;
hold_cmd:
    u[0] = uh[0];
    u[1] = uh[1];
    return mode;
}

int fs_fore_fast(struct fs_fore *F, const struct fs_hold *hold, double t, const struct fs_fast *f, double u[2])
{
    int mode = fast_tick(F, hold, t, f, u);
    /* Foresight3.fast: self.max_hist = max(self.max_hist, len(self.hist.buf)) */
    if (F->hist.n > F->max_hist) F->max_hist = F->hist.n;
    return mode;
}
