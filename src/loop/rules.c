/*
 * brake-lane and brake-ttc-hand, ported from fs/rules.py at dce0abc. The comments quote the reference.
 * Python's built-in max and min return the first argument unless a later one is strictly greater
 * (smaller): py_max and py_min.
 */
#include "rules.h"

#include <math.h>
#include <string.h>

#include "fs_math.h"
#include "fs_sched.h"

static inline double py_max(double a, double b)
{
    return b > a ? b : a;
}

static inline double py_min(double a, double b)
{
    return b < a ? b : a;
}

void fs_rule_init(struct fs_rule *r, int variant, int cap, double *log_yaw, double *log_dist, double *log_C,
                  double *log_S)
{
    memset(r, 0, sizeof *r);
    r->variant = variant;
    r->predict = variant != FS_RULE_LANE;          /* self.predict = variant != 'lane' */
    r->t_last = -1.0;
    r->disarm = -1.0;
    r->cap = cap;
    r->log_yaw = log_yaw;
    r->log_dist = log_dist;
    r->log_C = log_C;
    r->log_S = log_S;
}

int fs_segments(const double zr[FS_ZN], int seg[FS_ZN][2])
{
    /* ret = zr < X_MAX; y = zr * SIN_C */
    double y[FS_ZN];
    int ret[FS_ZN], n = 0, i = 0;
    for (int z = 0; z < FS_ZN; z++) {
        ret[z] = zr[z] < FS_X_MAX;
        y[z] = zr[z] * FS_SIN_C[z];
    }
    while (i < FS_ZN) {
        if (!ret[i]) {
            i++;
            continue;
        }
        int j = i;
        while (j + 1 < FS_ZN && ret[j + 1] &&
               (fabs(zr[j + 1] - zr[j]) < FS_SEG_DR || fabs(y[j + 1] - y[j]) < FS_SEG_DY))
            j++;
        seg[n][0] = i;
        seg[n][1] = j;
        n++;
        i = j + 1;
    }
    return n;
}

static inline const struct fs_cross *cross_at(const struct fs_track *tr, int i)
{
    return &tr->cross[(tr->c0 + i) % FS_MAX_CROSS];
}

int fs_track_vlat(const struct fs_track *tr, double t, double *vl)
{
    if (tr->far || tr->side == 0) return 0;
    /* c = [p for p in tr.cross if t - p[0] <= HIST]: the crossings are in time order, so a suffix */
    int first = 0;
    while (first < tr->nc && !(t - cross_at(tr, first)->t <= FS_HIST)) first++;
    if (tr->nc - first < 2) return 0;
    int last = tr->nc - 1, d = cross_at(tr, last)->dir, k = last;
    while (k > first && cross_at(tr, k - 1)->dir == d) k--;
    const struct fs_cross *a = cross_at(tr, k), *b = cross_at(tr, last);
    if (last - k + 1 < 2 || b->t - a->t < 0.04) return 0;
    double sl = (b->y - a->y) / (b->t - a->t);
    if (fabs(sl) < FS_VLAT_MIN) {
        *vl = 0.0;
        return 1;
    }
    /* float(np.clip(sl, -VLAT_MAX, VLAT_MAX)) */
    double m = sl > -FS_VLAT_MAX ? sl : -FS_VLAT_MAX;
    *vl = m < FS_VLAT_MAX ? m : FS_VLAT_MAX;
    return 1;
}

/* SegTracker.update. psi, ey: the vehicle's heading relative to the lane and lateral position in it. */
static void segtrack_update(struct fs_segtrack *st, double t, const double zr[FS_ZN], double psi, double ey)
{
    struct newtrack {
        int slot;                                   /* a matched track's slot; -1 for a new track */
        double x, y;
        int side, edge, i0, i1, far;
    } nw[FS_MAX_TRACKS];
    int seg[FS_ZN][2], ns = fs_segments(zr, seg), used[FS_MAX_TRACKS] = {0};
    double y0 = ey + FS_FRONT * fs_sin(psi);

    for (int s = 0; s < ns; s++) {
        int i0 = seg[s][0], i1 = seg[s][1], side, edge;
        double ye, xe;
        if (i1 < FS_ZN / 2) {                       /* right of the path: the inner edge is the upper one */
            side = -1, edge = i1;
            ye = zr[i1] * FS_SIN_E[i1 + 1];
        } else if (i0 >= FS_ZN / 2) {               /* left of it: the lower edge */
            side = 1, edge = i0;
            ye = zr[i0] * FS_SIN_E[i0];
        } else {                                    /* across the middle: in the path now */
            side = 0, edge = -1, ye = 0.0;
        }
        if (side) {
            xe = zr[edge] * FS_COS_C[edge];
        } else {
            xe = zr[i0];                            /* float(zr[i0:i1 + 1].min()) */
            for (int i = i0 + 1; i <= i1; i++)
                if (zr[i] < xe) xe = zr[i];
        }
        int best = -1;
        double bd = 0.0;
        for (int n = 0; n < st->n; n++) {
            const struct fs_track *tr = &st->pool[st->order[n]];
            if (used[n] || tr->side != side) continue;
            double dx = fabs(tr->x - xe), dy = fabs(tr->y - ye);
            if (dx < FS_GATE_X + 0.02 * xe && dy < FS_GATE_Y && (best < 0 || dx + dy < bd)) {
                best = n;
                bd = dx + dy;
            }
        }
        struct newtrack *nt = &nw[s];
        nt->slot = -1;
        if (best >= 0) {
            struct fs_track *tr = &st->pool[st->order[best]];
            nt->slot = st->order[best];
            used[best] = 1;
            if (side != 0 && (edge - tr->edge == 1 || edge - tr->edge == -1)) {
                /* the inner edge crossed the boundary between its old and new zone: at this moment it is on
                   that boundary, an exact lateral position */
                int b = edge > tr->edge ? edge : tr->edge;
                if (tr->nc == FS_MAX_CROSS) {       /* cannot happen: at most one crossing per tick within HIST */
                    tr->c0 = (tr->c0 + 1) % FS_MAX_CROSS;
                    tr->nc--;
                }
                struct fs_cross *c = &tr->cross[(tr->c0 + tr->nc) % FS_MAX_CROSS];
                c->t = t;
                c->y = y0 + zr[edge] * fs_sin(FS_Z_EDGES[b] + psi);
                c->dir = edge - tr->edge;
                tr->nc++;
                /* tr.cross = [c for c in tr.cross if t - c[0] <= HIST] */
                while (tr->nc > 0 && !(t - tr->cross[tr->c0].t <= FS_HIST)) {
                    tr->c0 = (tr->c0 + 1) % FS_MAX_CROSS;
                    tr->nc--;
                }
            }
        }
        nt->x = xe;
        nt->y = ye;
        nt->side = side;
        nt->edge = edge;
        nt->i0 = i0;
        nt->i1 = i1;
        nt->far = side != 0 && zr[edge] > FS_X_MAX - 1.5;
    }
    /* the tracks not matched end; new ones take free slots */
    for (int n = 0; n < st->n; n++)
        if (!used[n]) st->in_use[st->order[n]] = 0;
    int free_slot = 0;
    for (int s = 0; s < ns; s++) {
        struct newtrack *nt = &nw[s];
        int slot = nt->slot;
        if (slot < 0) {
            while (st->in_use[free_slot]) free_slot++;
            slot = free_slot;
            st->in_use[slot] = 1;
            st->pool[slot].c0 = 0;
            st->pool[slot].nc = 0;              /* tr.cross = [] */
        }
        struct fs_track *tr = &st->pool[slot];
        tr->x = nt->x;
        tr->y = nt->y;
        tr->side = nt->side;
        tr->edge = nt->edge;
        tr->i0 = nt->i0;
        tr->i1 = nt->i1;
        tr->far = nt->far;
        st->order[s] = slot;
    }
    st->n = ns;
}

int fs_ttc_trigger(const struct fs_segtrack *trk, double t, const struct fs_fast *f, double mu, double psi,
                   int predict)
{
    double v = 0.0 > f->vw ? 0.0 : f->vw;          /* max(f.vw, 0.0) */
    double t_stop = v / (0.9 * mu * FS_G) + 0.5;
    double yf = FS_FRONT * fs_sin(psi);
    for (int n = 0; n < trk->n; n++) {
        const struct fs_track *tr = &trk->pool[trk->order[n]];
        int got = 0, has = 0;
        double vl = 0.0;
        for (int i = tr->i0; i <= tr->i1; i++) {
            double close = -f->zv[i];
            if (close <= 0.3) continue;
            double th = FS_Z_CEN[i] + psi;
            if (f->zr[i] * fs_cos(th) <= 0.0) continue;
            double ttc = f->zr[i] / close;
            if (ttc > t_stop) continue;
            double y = yf + f->zr[i] * fs_sin(th);
            if (fabs(y) <= FS_RULE_W_PATH) return 1;
            if (!predict) continue;
            if (!got) {
                has = fs_track_vlat(tr, t, &vl);
                got = 1;
            }
            if (has && vl != 0.0) {                 /* if vl: */
                double y1 = y + vl * py_max(ttc - FS_WIN, 0.0), y2 = y + vl * (ttc + FS_WIN);
                if (py_min(y1, y2) <= FS_RULE_W_PATH && py_max(y1, y2) >= -FS_RULE_W_PATH) return 1;
            }
        }
    }
    return 0;
}

void fs_rule_lane_pose(const struct fs_rule *r, const struct fs_hold *h, double *psi, double *ey)
{
    if (!h->has_meas) {
        *psi = 0.0;
        *ey = 0.0;
        return;
    }
    /* k = min(max(int(round(self.cmd_obs_t / 0.001)), 0), len(self.log_yaw) - 1) */
    double kr = fs_round_even(h->cmd_obs_t / 0.001);
    int k = kr < 0.0 ? 0 : kr > (double)(r->nlog - 1) ? r->nlog - 1 : (int)kr;
    double kappa = h->meas.kappa;
    double dy = r->yaw - r->log_yaw[k];
    double ds = r->dist - r->log_dist[k];
    *psi = h->meas.epsi + dy - kappa * ds;
    double a = h->meas.epsi - r->log_yaw[k];
    double dC = r->C - r->log_C[k], dS = r->S - r->log_S[k];
    *ey = h->meas.ey + fs_cos(a) * dS + fs_sin(a) * dC;
}

void fs_rule_fast(struct fs_rule *r, const struct fs_hold *h, double t, const struct fs_fast *f, double u[2])
{
    double psi, ey, kappa, mu;
    fs_normal_fast(h, t, f, u);
    r->yaw += f->r * 0.001;
    r->dist += f->vw * 0.001;
    r->C += f->vw * fs_cos(r->yaw) * 0.001;
    r->S += f->vw * fs_sin(r->yaw) * 0.001;
    if (r->nlog < r->cap) {
        r->log_yaw[r->nlog] = r->yaw;
        r->log_dist[r->nlog] = r->dist;
        r->log_C[r->nlog] = r->C;
        r->log_S[r->nlog] = r->S;
        r->nlog++;
    }
    fs_rule_lane_pose(r, h, &psi, &ey);
    segtrack_update(&r->trk, t, f->zr, psi, ey);
    fs_hold_road(h, &kappa, &mu);
    int hit = fs_ttc_trigger(&r->trk, t, f, mu, psi, r->predict);
    r->cnt = hit ? r->cnt + 1 : 0;
    int trig = r->cnt >= FS_N_TICKS;
    if (trig) r->t_last = t;
    if (trig && !r->has_trig && t >= r->disarm) {
        r->has_trig = 1;
        r->t_trig = t;
        if (!r->has_first_trig) {                   /* self.log.setdefault('trig', t) */
            r->has_first_trig = 1;
            r->first_trig = t;
        }
    }
    if (r->has_trig) {
        /* both rules hand over: braking ends when the AI's first command made after the trigger arrives */
        if (h->cmd_obs_t >= r->t_trig) {
            r->has_trig = 0;
            r->disarm = t + 1.0;
        } else {
            u[1] = -10.0;
        }
    }
}
