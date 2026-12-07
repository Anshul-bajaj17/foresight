/*
 * Foresight's AI, ported from fs/reflex.py at dce0abc (fit_reflex, _fit, Hz, _gaps, _unknown_children,
 * _objects, _known, _known_cv, cast_boxes_e, thresholds_e, _cast_moving_box, radial_f, cast1, _zones_of)
 * and fs/foresight2.py (side_slip, nominal, _at). The reference computes on arrays of rows; here each row
 * (a pose, a probe, a future, a sample) is computed with the same expressions in the same order. The
 * comments quote the reference.
 *
 * Worker threads (PLAN.md decision 13) share work by fixed blocks of rows, each thread taking the next
 * block not yet taken. Every row's result depends on that row alone, except in the fit, which sums its
 * samples in FS_FIT_BLOCKS fixed blocks and adds the blocks' sums in block order; so the result is the
 * same, bit for bit, for any number of threads and any order in which they take the blocks.
 */
#define _POSIX_C_SOURCE 200809L
#include "foresee.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "fs_math.h"
#include "fs_num.h"
#include "fs_rng.h"
#include "hazard.h"
#include "net.h"
#include "zones.h"

static const double PI = 3.14159265358979323846;       /* Py_MATH_PI; math.radians multiplies by PI / 180 */

/* ------------------------------------------------------------------ worker threads */

struct pool_arg {
    struct fs_pool *p;
    int i;
};

struct fs_pool {
    int n;                                  /* threads, the caller included */
    int nworkers;                           /* threads started */
    pthread_t th[FS_MAX_THREADS];
    struct pool_arg arg[FS_MAX_THREADS];
    pthread_mutex_t mu;
    pthread_cond_t go, done;
    unsigned gen;                           /* the job's number */
    int pending, quit;
    void (*fn)(void *ctx, int block);
    void *ctx;
    int nblocks;
    atomic_int next;                        /* the next block not yet taken */
};

/* the blocks of the present job, until none is left */
static void pool_take(struct fs_pool *p, void (*fn)(void *, int), void *ctx, int nb)
{
    int b;
    while ((b = atomic_fetch_add_explicit(&p->next, 1, memory_order_relaxed)) < nb) fn(ctx, b);
}

static void *pool_main(void *a)
{
    struct pool_arg *pa = a;
    struct fs_pool *p = pa->p;
    unsigned seen = 0;
    pthread_mutex_lock(&p->mu);
    for (;;) {
        while (p->gen == seen && !p->quit) pthread_cond_wait(&p->go, &p->mu);
        if (p->quit) break;
        seen = p->gen;
        void (*fn)(void *, int) = p->fn;
        void *ctx = p->ctx;
        int nb = p->nblocks;
        pthread_mutex_unlock(&p->mu);
        pool_take(p, fn, ctx, nb);
        pthread_mutex_lock(&p->mu);
        if (--p->pending == 0) pthread_cond_signal(&p->done);
    }
    pthread_mutex_unlock(&p->mu);
    return NULL;
}

/* fn(ctx, b) for b = 0 .. nblocks - 1, each block on whichever thread takes it first */
static void pool_run(struct fs_pool *p, void (*fn)(void *, int), void *ctx, int nblocks)
{
    if (p->n <= 1) {
        for (int b = 0; b < nblocks; b++) fn(ctx, b);
        return;
    }
    pthread_mutex_lock(&p->mu);
    p->fn = fn;
    p->ctx = ctx;
    p->nblocks = nblocks;
    p->pending = p->n - 1;
    atomic_store_explicit(&p->next, 0, memory_order_relaxed);
    p->gen++;
    pthread_cond_broadcast(&p->go);
    pthread_mutex_unlock(&p->mu);
    pool_take(p, fn, ctx, nblocks);
    pthread_mutex_lock(&p->mu);
    while (p->pending > 0) pthread_cond_wait(&p->done, &p->mu);
    pthread_mutex_unlock(&p->mu);
}

#define WORK_BLOCKS 64                       /* blocks of probes and futures (any number gives the same bits) */

/* rows a .. e - 1 of block b of nb blocks of n rows */
static void block_rows(int n, int b, int nb, int *a, int *e)
{
    *a = (int)((long)n * b / nb);
    *e = (int)((long)n * (b + 1) / nb);
}

struct fs_foresee *fs_foresee_new(int threads)
{
    struct fs_foresee *F = calloc(1, sizeof *F);
    struct fs_pool *p = calloc(1, sizeof *p);
    if (!F || !p) {
        free(F);
        free(p);
        return NULL;
    }
    if (threads < 1) threads = 1;
    if (threads > FS_MAX_THREADS) threads = FS_MAX_THREADS;
    F->pool = p;
    p->n = 1;
    if (threads > 1) {
        if (pthread_mutex_init(&p->mu, NULL) != 0 || pthread_cond_init(&p->go, NULL) != 0 ||
            pthread_cond_init(&p->done, NULL) != 0) {
            free(p);
            free(F);
            return NULL;
        }
        /* with fewer threads than asked the results are the same, only slower */
        p->n = threads;
        for (int i = 1; i < threads; i++) {
            p->arg[i].p = p;
            p->arg[i].i = i;
            if (pthread_create(&p->th[i], NULL, pool_main, &p->arg[i]) != 0) break;
            p->nworkers = i;
        }
        p->n = p->nworkers + 1;
    }
    return F;
}

void fs_foresee_free(struct fs_foresee *F)
{
    if (!F) return;
    struct fs_pool *p = F->pool;
    if (p && p->nworkers > 0) {
        pthread_mutex_lock(&p->mu);
        p->quit = 1;
        pthread_cond_broadcast(&p->go);
        pthread_mutex_unlock(&p->mu);
        for (int i = 1; i <= p->nworkers; i++) pthread_join(p->th[i], NULL);
    }
    free(p);
    free(F);
}

/* ------------------------------------------------------------------ geometry */

/* cast_boxes_e for one pose: the range in each of the 72 extended zones to the boxes (RMAX if none) */
static void cast_boxes_e(double sx, double sy, double psi, const double (*bx)[4], int nb, double rr[FS_ZE])
{
    double dmin[2 * FS_ZE];
    for (int r = 0; r < 2 * FS_ZE; r++) {
        /* th = psi + RAYS_E; ix = 1.0 / np.cos(th); iy = 1.0 / np.sin(th) */
        double th = psi + FS_RAYS_E[r];
        double ix = 1.0 / fs_cos(th), iy = 1.0 / fs_sin(th), best = INFINITY;
        for (int b = 0; b < nb; b++) {
            double tx1 = (bx[b][0] - sx) * ix, tx2 = (bx[b][1] - sx) * ix;
            double ty1 = (bx[b][2] - sy) * iy, ty2 = (bx[b][3] - sy) * iy;
            double tmin = fs_nmax(fs_nmin(tx1, tx2), fs_nmin(ty1, ty2));
            double tmax = fs_nmin(fs_nmax(tx1, tx2), fs_nmax(ty1, ty2));
            double t0 = fs_nmax(tmin, 0.0);
            /* d = np.where(hit, np.maximum(tmin, 0.0), np.inf).min(-1) (d is never NaN) */
            double d = tmax >= t0 ? t0 : INFINITY;
            if (d < best) best = d;
        }
        dmin[r] = best;
    }
    /* np.minimum(np.minimum(d[:, :ZE], d[:, ZE:]), RMAX) */
    for (int z = 0; z < FS_ZE; z++) rr[z] = fs_nmin(fs_nmin(dmin[z], dmin[FS_ZE + z]), FS_RMAX);
}

/* thresholds_e(rlo) on rows 0 .. n - 1: the smallest of each row and its neighbours in time, less a margin */
static void thresholds_e(int n, const double (*rlo)[FS_ZE], double (*thr)[FS_ZE])
{
    for (int j = 0; j < n; j++) {
        for (int z = 0; z < FS_ZE; z++) {
            /* lt[1:] = np.minimum(lt[1:], rlo[:-1]); lt[:-1] = np.minimum(lt[:-1], rlo[1:]) */
            double lt = rlo[j][z];
            if (j > 0) lt = fs_nmin(lt, rlo[j - 1][z]);
            if (j < n - 1) lt = fs_nmin(lt, rlo[j + 1][z]);
            /* np.where(lt >= RMAX - 1e-6, RMAX - 1.0, lt - (0.3 + 0.04 * lt)); np.minimum(thr, DEV_RMAX) */
            double t = lt >= FS_RMAX - 1e-6 ? FS_RMAX - 1.0 : lt - (0.3 + 0.04 * lt);
            thr[j][z] = fs_nmin(t, FS_DEV_RMAX);
        }
    }
}

/* cast1 for one circle (fast.cast_circles with one circle: inf where it covers no zone) */
static void cast1(double sx, double sy, double ps, double cx, double cy, double cr, double rc[FS_ZN])
{
    int idx[FS_ZN];
    fs_cast_circles(sx, sy, ps, &cx, &cy, &cr, 1, rc, idx);
}

/* foresight2._at: the observation along the predicted drive at tau */
static void at_obs(const double o0[NOBS], const double x[NX], double tau, double o[NOBS])
{
    memcpy(o, o0, sizeof(double) * NOBS);
    fs_ego_to_obs(x, o);
    if (o0[O_PED] > 0.5) {
        o[O_PDX] = (o0[O_PDX] + o0[O_PVX] * tau) - x[X_S];
        o[O_PY] = o0[O_PY] + o0[O_PVY] * tau;
    }
    if (o0[O_ODX] < 99) o[O_ODX] = (o0[O_ODX] - o0[O_OV] * tau) - x[X_S];
}

/* ------------------------------------------------------------------ 1, 2: the drive and the thresholds */

/* foresight2.side_slip: the observed side slip corrected so that the nominal model's lateral acceleration
   matches the IMU's (one Newton step, at most 0.15 m/s) */
static double side_slip(const double o0[NOBS], double ay_meas, double mu, double kappa)
{
    double x0[NX], x1[NX], dx[NX], ay0, ay1;
    const double u[2] = {0.0, 0.0};
    fs_obs_to_ego(o0, x0);
    memcpy(x1, x0, sizeof x1);
    x1[X_VY] += 0.01;
    fs_deriv(x0, u, mu, mu, kappa, 0.0, 0.0, &FS_NOM_PARAMS, 1.0, dx, &ay0);
    fs_deriv(x1, u, mu, mu, kappa, 0.0, 0.0, &FS_NOM_PARAMS, 1.0, dx, &ay1);
    double g = (ay1 - ay0) / 0.01;
    if (fs_abs(g) < 1e-3) return o0[O_VY];
    return o0[O_VY] + np_clip((ay_meas - ay0) / g, -0.15, 0.15);
}

/* foresight2.nominal: the AI's own drive in rows of 10 ms, integrated in steps of 10 / sub ms; every P it
   observes the predicted state and its command takes effect L later */
static int nominal(const double o0[NOBS], const struct fs_sched_cmd *sched, int nsched, double P, double L,
                   double mu, double kappa, int n, int sub, double (*nx)[NX], double (*no)[NOBS], double (*nu)[2])
{
    struct fs_sched_cmd cmds[FS_MAX_SCHED + FS_RX_MAXN / 10 + 4];
    double x[NX], nxt = P, ay;
    int nc = 0;
    if (nsched < 1 || nsched > FS_MAX_SCHED) return -1;
    /* cmds = sorted(sched, key=lambda c: c[0]): stable */
    for (int i = 0; i < nsched; i++) {
        int k = nc++;
        while (k > 0 && cmds[k - 1].tau > sched[i].tau) {
            cmds[k] = cmds[k - 1];
            k--;
        }
        cmds[k] = sched[i];
    }
    fs_obs_to_ego(o0, x);
    for (int i = 0; i < n; i++) {
        double tau = (double)i * 0.01, o[NOBS];
        at_obs(o0, x, tau, o);
        if (tau >= nxt - 1e-9) {
            if (nc >= (int)(sizeof cmds / sizeof cmds[0])) return -1;
            cmds[nc].tau = nxt + L;
            fs_net(o, cmds[nc].u);
            nc++;
            nxt += P;
        }
        /* u = cmds[0][1]; then the last in the list whose time has come */
        const double *u = cmds[0].u;
        for (int c = 0; c < nc; c++)
            if (cmds[c].tau <= tau + 1e-9) u = cmds[c].u;
        memcpy(nx[i], x, sizeof(double) * NX);
        memcpy(no[i], o, sizeof(double) * NOBS);
        nu[i][0] = u[0];
        nu[i][1] = u[1];
        for (int k = 0; k < sub; k++) fs_step(x, u, 0.01 / (double)sub, mu, mu, kappa, 0.0, 0.0, &FS_NOM_PARAMS, 1.0, &ay);
    }
    return 0;
}

struct drive_ctx {
    struct fs_foresee *F;
    int oncoming;
};

/* the ranges of block b's rows over the 9 poses of the pose uncertainty: the street's, the oncoming car's */
static void drive_rows(void *vctx, int b)
{
    struct drive_ctx *c = vctx;
    struct fs_foresee *F = c->F;
    int j0, j1;
    block_rows(F->nthr, b, FS_FIT_BLOCKS, &j0, &j1);
    for (int j = j0; j < j1; j++) {
        /* SY = syt + dyp * np.cos(pst); PS = pst + dpp */
        double cps = fs_cos(F->ps[j]);
        for (int p = 0; p < 9; p++) {
            double SX = F->sx[j], SY = F->sy[j] + FS_PERT_DY[p] * cps, PS = F->ps[j] + FS_PERT_DP[p];
            if (F->nbx > 0) {
                cast_boxes_e(SX, SY, PS, (const double (*)[4])F->bx, F->nbx, F->r9[j][p]);
            } else {
                for (int z = 0; z < FS_ZE; z++) F->r9[j][p][z] = FS_RMAX;
            }
            if (c->oncoming) {
                /* ob = [fr[j], fr[j] + 4.5, 2.6, 4.4] */
                const double ob[1][4] = {{F->fr[j], F->fr[j] + 4.5, 2.6, 4.4}};
                cast_boxes_e(SX, SY, PS, ob, 1, F->ro9[j][p]);
            }
        }
    }
}

int fs_foresee_drive(struct fs_foresee *F, const struct fs_cycle_in *in, struct fs_reflex *R)
{
    double o0[NOBS];
    memset(R, 0, sizeof *R);
    if (in->nboxes < 0 || in->nboxes > FS_MAX_BX) return -1;
    /* kappa, mu = float(o0[I['kappa']]), float(o0[I['mu']]); o0[I['vy']] = side_slip(o0, ay_meas, mu, kappa) */
    memcpy(o0, in->o0, sizeof o0);
    double kappa = o0[O_KAPPA], mu = o0[O_MU];
    if (in->has_ay) o0[O_VY] = side_slip(in->o0, in->ay_meas, mu, kappa);
    memcpy(F->o_used, o0, sizeof o0);
    R->t_obs = in->t_obs;
    R->kappa = kappa;
    R->mu = mu;
    /* nominal(net, o0, sched, cfg.P, cfg.L, mu, kappa, n=120 if stall_ok else 50, sub=2) */
    int n = in->stall_slots ? 120 : 50;
    if (nominal(o0, in->sched, in->nsched, FS_P, FS_L, mu, kappa, n, 2, F->nx, F->no, F->nu) != 0) return -1;
    F->n = R->n = n;
    for (int j = 0; j < n; j++) {
        R->s_plan[j] = F->nx[j][X_S] - F->nx[0][X_S];
        R->psi_plan[j] = (F->nx[j][X_EPSI] - F->nx[0][X_EPSI]) + kappa * (F->nx[j][X_S] - F->nx[0][X_S]);
        R->v_plan[j] = F->nx[j][X_VX];
        R->epsi_plan[j] = F->nx[j][X_EPSI];
        /* sx, sy, ps = sensor_pose(s_abs + nx[:, 0], nx[:, 1], nx[:, 2]) */
        fs_sensor_pose(in->s_abs + F->nx[j][X_S], F->nx[j][X_EY], F->nx[j][X_EPSI], &F->sx[j], &F->sy[j], &F->ps[j]);
    }
    int nthr = in->stall_slots ? n : (n < 41 ? n : 41);
    F->nthr = nthr;
    /* bx = bx[(bx[:, 0] < sxt.max() + RMAX + 5) & (bx[:, 1] > sxt.min() - 1)] */
    double smax = F->sx[0], smin = F->sx[0];
    for (int j = 1; j < nthr; j++) {
        smax = fs_nmax(smax, F->sx[j]);
        smin = fs_nmin(smin, F->sx[j]);
    }
    F->nbx = 0;
    for (int b = 0; b < in->nboxes; b++) {
        if (in->boxes[b][0] < (smax + FS_RMAX) + 5 && in->boxes[b][1] > smin - 1)
            memcpy(F->bx[F->nbx++], in->boxes[b], sizeof(double) * 4);
    }
    /* the oncoming car: f0 = s_abs + FRONT + o0[I['odx']]; fr = f0 - o0[I['ov']] * STEP * np.arange(n) */
    struct drive_ctx dc = {F, o0[O_ODX] < 99};
    if (dc.oncoming) {
        double f0 = (in->s_abs + FS_FRONT) + o0[O_ODX], ovs = o0[O_OV] * FS_STEP;
        for (int j = 0; j < n; j++) F->fr[j] = f0 - ovs * (double)j;
    }
    pool_run(F->pool, drive_rows, &dc, FS_FIT_BLOCKS);
    /* R.thr_s = thresholds_e(r9.min(1)); R.rhat_s = r9[:, NP // 2]; past nthr: -1 and RMAX */
    double (*lo9)[FS_ZE] = F->lo9;
    for (int j = 0; j < nthr; j++)
        for (int z = 0; z < FS_ZE; z++) {
            double m = F->r9[j][0][z];
            for (int p = 1; p < 9; p++) m = fs_nmin(m, F->r9[j][p][z]);
            lo9[j][z] = m;
            F->rhat_s[j][z] = F->r9[j][4][z];
        }
    thresholds_e(nthr, (const double (*)[FS_ZE])lo9, R->thr_s);
    for (int j = nthr; j < n; j++)
        for (int z = 0; z < FS_ZE; z++) {
            R->thr_s[j][z] = -1.0;
            F->rhat_s[j][z] = FS_RMAX;
        }
    F->has_rhat_o = 0;
    if (dc.oncoming) {
        R->has_o = R->has_ov = 1;
        R->ov = o0[O_OV];
        F->has_rhat_o = 1;
        for (int j = 0; j < nthr; j++)
            for (int z = 0; z < FS_ZE; z++) {
                double m = F->ro9[j][0][z];
                for (int p = 1; p < 9; p++) m = fs_nmin(m, F->ro9[j][p][z]);
                lo9[j][z] = m;
                F->rhat_o[j][z] = F->ro9[j][4][z];
            }
        thresholds_e(nthr, (const double (*)[FS_ZE])lo9, R->thr_o);
        for (int j = nthr; j < n; j++)
            for (int z = 0; z < FS_ZE; z++) {
                R->thr_o[j][z] = FS_RMAX - 1.0;
                F->rhat_o[j][z] = FS_RMAX;
            }
    }
    /* along the predicted drive itself (no heading shift): rhat60, thr60 */
    int lo0[FS_ZN], hi0[FS_ZN];
    fs_shift_index(0.0, lo0, hi0);
    for (int j = 0; j < n; j++)
        for (int z = 0; z < FS_ZN; z++) {
            double sl = F->rhat_s[j][lo0[z]], sh = F->rhat_s[j][hi0[z]];
            double tl = R->thr_s[j][lo0[z]], th = R->thr_s[j][hi0[z]];
            if (F->has_rhat_o) {
                sl = fs_nmin(sl, F->rhat_o[j][lo0[z]]);
                sh = fs_nmin(sh, F->rhat_o[j][hi0[z]]);
                tl = fs_nmin(tl, R->thr_o[j][lo0[z]]);
                th = fs_nmin(th, R->thr_o[j][hi0[z]]);
            }
            F->rhat60[j][z] = fs_nmin(sl, sh);
            F->thr60[j][z] = fs_nmin(tl, th);
        }
    /* the tracked object: cx = s_abs + FRONT + o0[pdx] + o0[pvx] * tt; R.known = its place in the sensor's frame */
    if (o0[O_PED] > 0.5) {
        R->has_known = 1;
        for (int j = 0; j < n; j++) {
            double tt = FS_STEP * (double)j;
            double cx = ((in->s_abs + FS_FRONT) + o0[O_PDX]) + o0[O_PVX] * tt, cy = o0[O_PY] + o0[O_PVY] * tt;
            double dxw = cx - F->sx[j], dyw = cy - F->sy[j], c = fs_cos(F->ps[j]), s = fs_sin(F->ps[j]);
            R->known[j][0] = dxw * c + dyw * s;
            R->known[j][1] = -dxw * s + dyw * c;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ 3: imagined hazards */

static int hz_add(struct fs_hz *h, double x, double y, double ux, double uy, double v, double vmax, double acc,
                  double t_start, double left, double t_dec, double t_exist, double rad, int kind, double v0, int twin)
{
    if (h->n >= FS_MAX_HZ) return -1;
    int i = h->n++;
    h->x[i] = x;
    h->y[i] = y;
    h->ux[i] = ux;
    h->uy[i] = uy;
    h->v[i] = v;
    h->vmax[i] = vmax;
    h->acc[i] = acc;
    h->t_start[i] = t_start;
    h->left[i] = left;
    h->t_dec[i] = t_dec;
    h->t_exist[i] = t_exist;
    h->rad[i] = rad;
    h->kind[i] = (unsigned char)kind;
    h->v0[i] = v0;
    h->started[i] = 0;
    h->twin[i] = twin;
    return 0;
}

/* Hz.take: row si of src becomes row di of dst */
static void hz_copy(struct fs_hz *dst, int di, const struct fs_hz *src, int si)
{
    dst->x[di] = src->x[si];
    dst->y[di] = src->y[si];
    dst->ux[di] = src->ux[si];
    dst->uy[di] = src->uy[si];
    dst->v[di] = src->v[si];
    dst->vmax[di] = src->vmax[si];
    dst->acc[di] = src->acc[si];
    dst->t_start[di] = src->t_start[si];
    dst->left[di] = src->left[si];
    dst->t_dec[di] = src->t_dec[si];
    dst->t_exist[di] = src->t_exist[si];
    dst->rad[di] = src->rad[si];
    dst->kind[di] = src->kind[si];
    dst->v0[di] = src->v0[si];
    dst->started[di] = src->started[si];
    dst->twin[di] = src->twin[si];
}

/* Hz.vel(tau) for row i */
static void hz_vel(const struct fs_hz *h, int i, double tau, double *vx, double *vy)
{
    /* s = np.where(tau >= self.t_start, self.v, 0.0); s * self.ux, s * self.uy */
    double s = tau >= h->t_start[i] ? h->v[i] : 0.0;
    *vx = s * h->ux[i];
    *vy = s * h->uy[i];
}

/* Hz.step(tau, dt) for row i */
static void hz_step(struct fs_hz *h, int i, double tau, double dt)
{
    int go = tau >= h->t_start[i];
    /* first = go & (self.v0 > 0.0) & ~self.started; self.v = np.where(first, self.v0, self.v) */
    if (go && h->v0[i] > 0.0 && !h->started[i]) h->v[i] = h->v0[i];
    if (go) h->started[i] = 1;
    double v = h->v[i];
    /* dec = (tau >= self.t_dec) | (self.left <= self.v ** 2 / 8.0) */
    int dec = tau >= h->t_dec[i] || h->left[i] <= (v * v) / 8.0;
    double nv = dec ? fs_nmax(v - 4.0 * dt, 0.0) : fs_nmin(v + h->acc[i] * dt, h->vmax[i]);
    if (go) h->v[i] = nv;
    /* mv = np.where(go, self.v * dt, 0.0); x += mv * ux; y += mv * uy; left -= mv */
    double mv = go ? h->v[i] * dt : 0.0;
    h->x[i] = h->x[i] + mv * h->ux[i];
    h->y[i] = h->y[i] + mv * h->uy[i];
    h->left[i] = h->left[i] - mv;
}

/* _unknown_children: a child stepping out of each gap of the parked row ahead */
static int unknown_children(struct fs_hz *h, double sx0, double v0, double ypark, const double (*boxes)[4], int nboxes,
                            double w_end)
{
    double b[FS_MAX_BX][4], ts[64];
    const double depths[2] = {0.3, 0.8}, vcs[3] = {1.0, 2.0, 3.0}, angs[3] = {-30.0, 0.0, 30.0}, runs[2] = {0.0, 1.0};
    const double stops[3] = {INFINITY, FS_STOP_LINES[0], FS_STOP_LINES[1]};
    int nb = 0;
    /* _gaps: b = boxes[np.abs(boxes[:, 3] - ypark) < 1e-6], sorted by x0 */
    for (int k = 0; k < nboxes; k++) {
        if (!(fs_abs(boxes[k][3] - ypark) < 1e-6)) continue;
        int m = nb++;
        while (m > 0 && b[m - 1][0] > boxes[k][0]) {
            memcpy(b[m], b[m - 1], sizeof b[m]);
            m--;
        }
        memcpy(b[m], boxes[k], sizeof b[m]);
    }
    int nts = np_arange(-0.8, w_end + 1e-9, 0.1, ts, 64);
    if (nts < 0) return -1;
    int base = h->n;
    for (int k = 0; k + 1 < nb; k++) {
        double g0 = b[k][1], g1 = b[k + 1][0];
        /* gaps wider than 0.3 m, with sx0 + 1.0 <= 0.5 * (g0 + g1) <= sx0 + 36.0 + v0 * W_END */
        if (!(g1 - g0 > 0.3)) continue;
        double xc = 0.5 * (g0 + g1);
        if (!(sx0 + 1.0 <= xc && xc <= (sx0 + 36.0) + v0 * w_end)) continue;
        for (int d = 0; d < 2; d++)
            for (int a = 0; a < 3; a++)
                for (int g = 0; g < 3; g++)
                    for (int r = 0; r < 2; r++)
                        for (int t = 0; t < nts; t++)
                            for (int s = 0; s < 3; s++) {
                                double y = (ypark - depths[d]) - FS_PED_R;
                                double th = angs[g] * (PI / 180.0);
                                double ux = fs_sin(th), uy = fs_cos(th);
                                /* lat = ypark + stop - (y + PED_R); travel = lat / np.maximum(uy, 0.3) */
                                double lat = stops[s] - stops[s] == 0.0 ? (ypark + stops[s]) - (y + FS_PED_R) : INFINITY;
                                double travel = lat - lat == 0.0 ? lat / fs_nmax(uy, 0.3) : INFINITY;
                                int local = h->n - base;
                                /* h.v0 = vc * run; h.twin = the walking twin (stop = inf, first of each 3) */
                                if (hz_add(h, xc, y, ux, uy, 0.0, vcs[a], 4.0, ts[t], travel, INFINITY, -INFINITY,
                                           FS_PED_R, FS_HZ_CHILD, vcs[a] * runs[r], base + local - local % 3) != 0)
                                    return -1;
                            }
    }
    return 0;
}

/* _objects: an object appearing in the lane */
static int objects(struct fs_hz *h, double sx0, double w_end)
{
    double dxs[32], tas[32];
    const double ys[5] = {-1.2, -0.6, 0.0, 0.6, 1.2};
    int ndx = np_arange(6.0, 36.01, 2.5, dxs, 32), nta = np_arange(0.0, w_end + 1e-9, 0.08, tas, 32);
    if (ndx < 0 || nta < 0) return -1;
    for (int a = 0; a < ndx; a++)
        for (int k = 0; k < 5; k++)
            for (int t = 0; t < nta; t++)
                if (hz_add(h, sx0 + dxs[a], ys[k], 0.0, 1.0, 0.0, 0.0, 0.0, INFINITY, INFINITY, INFINITY, tas[t], FS_OBJ_R,
                           FS_HZ_OBJECT, 0.0, h->n) != 0)
                    return -1;
    return 0;
}

/* _known: the futures of the object the AI tracks */
static int known_futures(struct fs_hz *h, const double o0[NOBS], double s_abs)
{
    double x0 = (s_abs + FS_FRONT) + o0[O_PDX], y0 = o0[O_PY], vx = o0[O_PVX], vy = o0[O_PVY];
    double sp = fs_hypot(vx, vy);
    int kind = (sp < 0.3 && fs_abs(y0) <= 1.5) ? FS_HZ_OBJECT : FS_HZ_KNOWN;
    if (sp < 0.3) {
        /* stays */
        if (hz_add(h, x0, y0, 0.0, 1.0, 0.0, 0.0, 4.0, INFINITY, INFINITY, INFINITY, -INFINITY, FS_PED_R, kind, 0.0,
                   h->n) != 0)
            return -1;
        if (fs_abs(y0) > 1.5) {
            /* beside the road: may start to walk toward it */
            const double vcs[3] = {1.0, 2.0, 3.0}, angs[3] = {-20.0, 0.0, 20.0}, tss[3] = {0.0, 0.1, 0.2};
            const double decs[2] = {INFINITY, 0.35};
            double toward = y0 < 0 ? 1.0 : -1.0;
            for (int a = 0; a < 3; a++)
                for (int g = 0; g < 3; g++)
                    for (int t = 0; t < 3; t++)
                        for (int d = 0; d < 2; d++) {
                            double ar = angs[g] * (PI / 180.0);
                            if (hz_add(h, x0, y0, fs_sin(ar), toward * fs_cos(ar), 0.0, vcs[a], 4.0, tss[t], INFINITY,
                                       tss[t] + decs[d], -INFINITY, FS_PED_R, kind, 0.0, h->n) != 0)
                                return -1;
                        }
        }
        return 0;
    }
    const double fs_[3] = {0.7, 1.0, 1.3}, turns[3] = {-15.0, 0.0, 15.0}, decs[4] = {INFINITY, 0.0, 0.1, 0.2};
    double ux = vx / sp, uy = vy / sp;
    for (int f = 0; f < 3; f++)
        for (int k = 0; k < 3; k++) {
            double c = fs_cos(turns[k] * (PI / 180.0)), s = fs_sin(turns[k] * (PI / 180.0));
            double tx = ux * c - uy * s, ty = ux * s + uy * c;
            for (int d = 0; d < 4; d++)
                if (hz_add(h, x0, y0, tx, ty, sp * fs_[f], sp * fs_[f], 4.0, -1.0, INFINITY, decs[d], -INFINITY, FS_PED_R,
                           kind, 0.0, h->n) != 0)
                    return -1;
        }
    return 0;
}

/* ------------------------------------------------------------------ 3: when each hazard first shows */

struct probe_ctx {
    struct fs_foresee *F;
    int j;
    double tau, vxw, vyw;
    double ct[FS_ZN], st[FS_ZN];
};

/* one step of block b's probes: for those not yet seen, do the zones along the predicted drive show them? */
static void probe_rows(void *vctx, int b)
{
    struct probe_ctx *c = vctx;
    struct fs_foresee *F = c->F;
    struct fs_hz *h = &F->probe;
    int a, e, j = c->j;
    double tau = c->tau;
    block_rows(h->n, b, WORK_BLOCKS, &a, &e);
    for (int p = a; p < e; p++) {
        if (F->tp[p] - F->tp[p] != 0.0) {          /* need = ~np.isfinite(tp) */
            double rc[FS_ZN], hvx, hvy;
            /* rc = _zones_of(sub, tau, sx[j], sy[j], ps[j]); vis = rc < rhat60[j] */
            if (tau >= h->t_exist[p]) {
                cast1(F->sx[j], F->sy[j], F->ps[j], h->x[p], h->y[p], h->rad[p], rc);
            } else {
                for (int z = 0; z < FS_ZN; z++) rc[z] = INFINITY;
            }
            hz_vel(h, p, tau, &hvx, &hvy);
            uint64_t m = 0;
            int hit = 0;
            for (int z = 0; z < FS_ZN; z++) {
                int vis = rc[z] < F->rhat60[j][z];
                /* rho_z = radial_f(ps[j], vxw, vyw, hvx, hvy) + nx[j, 3] * COS_C */
                double rho_z = ((hvx - c->vxw) * c->ct[z] + (hvy - c->vyw) * c->st[z]) + F->nx[j][X_VX] * FS_COS_C[z];
                int mnow = vis && fs_abs(rho_z) > FS_MOV_THR && rc[z] < FS_DEV_RMAX;
                /* hit = (vis & (rc < thr60[j])).any(1) | (mnow & pmov[ii]).any(1) */
                if ((vis && rc[z] < F->thr60[j][z]) || (mnow && ((F->pmov[p] >> z) & 1u))) hit = 1;
                if (mnow) m |= (uint64_t)1 << z;
            }
            F->pmov[p] = m;
            if (hit) F->tp[p] = tau;
        }
        hz_step(h, p, tau, FS_STEP);                /* probe.step(tau, STEP): every probe */
    }
}

/* ------------------------------------------------------------------ 4: the futures */

struct fut_ctx {
    struct fs_foresee *F;
    const struct fs_cycle_in *in;
    const struct fs_reflex *R;
    int j, dev_o, known;
    double tau, kappa, mu;
};

/* the scene's and the thresholds' lookup with one shift */
static void lookup2(const struct fs_foresee *F, const struct fs_reflex *R, double s, int j_t, double dpsi,
                    double scene[FS_ZN], double thr[FS_ZN])
{
    int lo[FS_ZN], hi[FS_ZN], a = 0, b = R->n, n = R->n;
    fs_shift_index(dpsi, lo, hi);
    while (a < b) {
        int m = a + (b - a) / 2;
        if (s < R->s_plan[m]) b = m;
        else a = m + 1;
    }
    int js = a - 1 < 0 ? 0 : a - 1 > n - 1 ? n - 1 : a - 1;
    int jt = j_t < 0 ? 0 : j_t > n - 1 ? n - 1 : j_t;
    for (int z = 0; z < FS_ZN; z++) {
        double sc = fs_nmin(F->rhat_s[js][lo[z]], F->rhat_s[js][hi[z]]);
        double th = fs_nmin(R->thr_s[js][lo[z]], R->thr_s[js][hi[z]]);
        if (F->has_rhat_o) sc = fs_nmin(sc, fs_nmin(F->rhat_o[jt][lo[z]], F->rhat_o[jt][hi[z]]));
        if (R->has_o) th = fs_nmin(th, fs_nmin(R->thr_o[jt][lo[z]], R->thr_o[jt][hi[z]]));
        scene[z] = sc;
        thr[z] = th;
    }
}

/* step j of one future: what the zones show of its hazard, the hazard's features, and the network's
   command if the future reacts */
static void future_sense(const struct fut_ctx *c, int i)
{
    struct fs_foresee *F = c->F;
    const struct fs_hz *h = &F->fut;
    const double *o0 = F->o_used;
    const int j = c->j;
    const double tau = c->tau;
    double *Xa = F->X[i];
    /* react = tau >= t_trig - 1e-9; X = np.where(react[:, None], X, nx[j][None]) */
    int react = tau >= F->t_trig[i] - 1e-9;
    F->react[i] = (unsigned char)react;
    if (!react) memcpy(Xa, F->nx[j], sizeof(double) * NX);
    F->has[i] = 0;
    F->fx[i] = F->fylo[i] = F->fyhi[i] = F->frho[i] = F->fnz[i] = NAN;
    F->u[i][0] = F->nu[j][0];
    F->u[i][1] = F->nu[j][1];
    /* idx: every future with a tracked object in view, else those whose hazard shows from one step before */
    if (!(c->dev_o || tau >= F->t_trig[i] - FS_STEP - 1e-9)) return;
    double c2 = fs_cos(Xa[X_EPSI]), s2 = fs_sin(Xa[X_EPSI]);
    /* sxh, syh, psh = sensor_pose(s_abs + Xa[:, 0], Xa[:, 1], Xa[:, 2]) */
    double sxh = (c->in->s_abs + Xa[X_S]) + FS_FRONT * c2, syh = Xa[X_EY] + FS_FRONT * s2, psh = Xa[X_EPSI];
    double rc[FS_ZN], rk[FS_ZN], scene[FS_ZN], thr[FS_ZN], zv[FS_ZN], zr[FS_ZN];
    unsigned char kz[FS_ZN], dev[FS_ZN];
    if (tau >= h->t_exist[i]) {
        cast1(sxh, syh, psh, h->x[i], h->y[i], h->rad[i], rc);
    } else {
        for (int z = 0; z < FS_ZN; z++) rc[z] = INFINITY;
    }
    memset(kz, 0, sizeof kz);
    if (c->dev_o && h->kind[i] != FS_HZ_KNOWN) {
        /* rk = _known_cv(...): the tracked object at constant velocity; kz = ka & (rk < rc); rc = where(kz, rk, rc) */
        double cx = ((c->in->s_abs + FS_FRONT) + o0[O_PDX]) + o0[O_PVX] * tau, cy = o0[O_PY] + o0[O_PVY] * tau;
        cast1(sxh, syh, psh, cx, cy, FS_PED_R, rk);
        for (int z = 0; z < FS_ZN; z++)
            if (rk[z] < rc[z]) {
                kz[z] = 1;
                rc[z] = rk[z];
            }
    }
    /* s_rel = Xa[:, 0] - nx[0, 0]; dpsi = ((Xa[:, 2] - nx[0, 2]) + kappa * s_rel) - R.psi_plan[j] */
    double s_rel = Xa[X_S] - F->nx[0][X_S];
    double dpsi = ((Xa[X_EPSI] - F->nx[0][X_EPSI]) + c->kappa * s_rel) - c->R->psi_plan[j];
    lookup2(F, c->R, s_rel, j, dpsi, scene, thr);
    double hvx, hvy;
    hz_vel(h, i, tau, &hvx, &hvy);
    double vxw = Xa[X_VX] * c2 - Xa[X_VY] * s2, vyw = Xa[X_VX] * s2 + Xa[X_VY] * c2, vw = Xa[X_VX];
    uint64_t m = 0;
    for (int z = 0; z < FS_ZN; z++) {
        /* zv = radial_f(psh, vxw, vyw, hvx, hvy), where kz the tracked one's (radial_f with its velocity) */
        double ct = c2 * FS_COS_C[z] - s2 * FS_SIN_C[z], st = s2 * FS_COS_C[z] + c2 * FS_SIN_C[z];
        zv[z] = kz[z] ? (o0[O_PVX] - vxw) * ct + (o0[O_PVY] - vyw) * st : (hvx - vxw) * ct + (hvy - vyw) * st;
        int vis = rc[z] < scene[z];
        /* mnow = vis & (np.abs(zv + vw * COS_C) > MOV_THR) & (rc < DEV_RMAX) */
        int mnow = vis && fs_abs(zv[z] + vw * FS_COS_C[z]) > FS_MOV_THR && rc[z] < FS_DEV_RMAX;
        /* dev = (vis & (rc < thr)) | (mnow & mprev[idx]) */
        dev[z] = (unsigned char)((vis && rc[z] < thr[z]) || (mnow && ((F->mprev[i] >> z) & 1u)));
        if (mnow) m |= (uint64_t)1 << z;
        zr[z] = dev[z] ? rc[z] : FS_RMAX;
    }
    F->mprev[i] = m;
    struct fs_snap sn;
    fs_snap(zr, zv, vw, dev, &sn);
    F->has[i] = (unsigned char)sn.has;
    F->fx[i] = sn.x;
    F->fylo[i] = sn.ylo;
    F->fyhi[i] = sn.yhi;
    F->frho[i] = sn.rho;
    F->fnz[i] = sn.fnz;
    if (sn.has) {
        /* newseg = has & ((tau - last_t >= GAP_T - 1e-9) | (|x - last_x| > JUMP_X) | (|ylo - last_y| > JUMP_Y)) */
        if (tau - F->last_t[i] >= FS_GAP_T - 1e-9 || fs_abs(sn.x - F->last_x[i]) > FS_JUMP_X ||
            fs_abs(sn.ylo - F->last_y[i]) > FS_JUMP_Y) {
            F->t_first[i] = tau;
            F->seg_j[i] = j;
        }
        F->last_t[i] = tau;
        F->last_x[i] = sn.x;
        F->last_y[i] = sn.ylo;
    }
    if (!react) return;
    /* the network on the true imagined situation */
    double o[NOBS];
    memcpy(o, F->no[j], sizeof o);
    fs_ego_to_obs(Xa, o);
    double fr = (c->in->s_abs + Xa[X_S]) + FS_FRONT * c2, dxh = h->x[i] - fr;
    o[O_PED] = 1.0;
    o[O_PDX] = dxh;
    o[O_PY] = h->y[i];
    o[O_PVX] = hvx;
    o[O_PVY] = hvy;
    if (c->known) {
        /* the tracked one stays in the observation when it is nearer than this future's hazard */
        double kdx = (((c->in->s_abs + FS_FRONT) + o0[O_PDX]) + o0[O_PVX] * tau) - fr;
        if (h->kind[i] != FS_HZ_KNOWN && kdx < dxh) {
            o[O_PDX] = kdx;
            o[O_PY] = o0[O_PY] + o0[O_PVY] * tau;
            o[O_PVX] = o0[O_PVX];
            o[O_PVY] = o0[O_PVY];
        }
    }
    if (!(tau >= h->t_exist[i])) o[O_PED] = 0.0;
    if (o0[O_ODX] < 99) o[O_ODX] = (o0[O_ODX] - o0[O_OV] * tau) - Xa[X_S];
    fs_net(o, F->u[i]);
}

static void fut_sense_rows(void *vctx, int b)
{
    const struct fut_ctx *c = vctx;
    int a, e;
    block_rows(c->F->fut.n, b, WORK_BLOCKS, &a, &e);
    for (int i = a; i < e; i++) future_sense(c, i);
}

/* the futures move on: X = np.where(react, two steps of 5 ms, nx[j + 1]); hz.step(tau, STEP) */
static void fut_advance_rows(void *vctx, int b)
{
    const struct fut_ctx *c = vctx;
    struct fs_foresee *F = c->F;
    int a, e;
    block_rows(F->fut.n, b, WORK_BLOCKS, &a, &e);
    for (int i = a; i < e; i++) {
        if (F->react[i]) {
            double ay;
            for (int k = 0; k < 2; k++)
                fs_step(F->X[i], F->u[i], FS_STEP / 2.0, c->mu, c->mu, c->kappa, 0.0, 0.0, &FS_NOM_PARAMS, 1.0, &ay);
        } else {
            memcpy(F->X[i], F->nx[c->j + 1], sizeof(double) * NX);
        }
        hz_step(&F->fut, i, c->tau, FS_STEP);
    }
}

int fs_foresee_futures(struct fs_foresee *F, const struct fs_cycle_in *in, struct fs_reflex *R)
{
    const double *o0 = F->o_used;
    const int n = F->n;
    const double kappa = o0[O_KAPPA], mu = o0[O_MU];
    /* W_END = cfg.P + cfg.L + 0.05; J1 = min(int(round(HORIZON / STEP)) + 1, n - 1) */
    const double w_end = (FS_P + FS_L) + 0.05, lf = FS_LF;
    int J1 = (int)fs_round_even(FS_HORIZON / FS_STEP) + 1;
    if (J1 > n - 1) J1 = n - 1;
    const int k_hist = (int)fs_round_even(FS_HIST_T / FS_STEP);
    double ypark = o0[O_YPARK];
    struct fs_hz *hz = &F->hz;
    F->nsamp = 0;
    R->n_futures = R->n_samples = 0;
    R->has_model = 0;
    hz->n = 0;
    if (in->nboxes > 0 && ypark > FS_NO_PARK + 0.1 && kappa == 0.0)
        if (unknown_children(hz, F->sx[0], F->nx[0][X_VX], ypark, in->boxes, in->nboxes, w_end) != 0) return -1;
    if (kappa == 0.0 && objects(hz, F->sx[0], w_end) != 0) return -1;
    int known = o0[O_PED] > 0.5;
    if (known && kappa == 0.0 && known_futures(hz, o0, in->s_abs) != 0) return -1;
    if (hz->n == 0) return 0;

    /* 1) when each unknown hazard first shows in the zones along the predicted drive */
    const int H0 = hz->n;
    int np_ = 0;
    for (int i = 0; i < H0; i++) {
        double tt = hz->kind[i] == FS_HZ_KNOWN ? 0.0 : INFINITY;
        if (hz->kind[i] == FS_HZ_OBJECT && hz->t_exist[i] == -INFINITY) tt = 0.0;
        F->t_trig[i] = tt;
        int walk = hz->kind[i] != FS_HZ_CHILD || !(hz->left[i] - hz->left[i] == 0.0);
        if (!(tt - tt == 0.0) && walk) {
            F->pidx[np_] = i;
            hz_copy(&F->probe, np_, hz, i);
            np_++;
        }
    }
    F->probe.n = np_;
    for (int p = 0; p < np_; p++) {
        F->tp[p] = INFINITY;
        F->pmov[p] = 0;
    }
    struct probe_ctx pc;
    pc.F = F;
    for (int j = 0; j < J1; j++) {
        double tau = (double)j * FS_STEP;
        if (tau > w_end + 1e-9) break;
        pc.j = j;
        pc.tau = tau;
        /* vxw = nx[j, 3] * cos(nx[j, 2]) - nx[j, 4] * sin(nx[j, 2]); vyw likewise; radial_f's ct, st for ps[j] */
        double ce = fs_cos(F->nx[j][X_EPSI]), se = fs_sin(F->nx[j][X_EPSI]);
        pc.vxw = F->nx[j][X_VX] * ce - F->nx[j][X_VY] * se;
        pc.vyw = F->nx[j][X_VX] * se + F->nx[j][X_VY] * ce;
        double c = fs_cos(F->ps[j]), s = fs_sin(F->ps[j]);
        for (int z = 0; z < FS_ZN; z++) {
            pc.ct[z] = c * FS_COS_C[z] - s * FS_SIN_C[z];
            pc.st[z] = s * FS_COS_C[z] + c * FS_SIN_C[z];
        }
        pool_run(F->pool, probe_rows, &pc, WORK_BLOCKS);
    }
    for (int p = 0; p < np_; p++) F->t_trig[F->pidx[p]] = F->tp[p];
    /* a stopping child shows when its walking twin does */
    for (int i = 0; i < H0; i++)
        if (hz->kind[i] == FS_HZ_CHILD && hz->left[i] - hz->left[i] == 0.0) F->t_trig[i] = F->t_trig[hz->twin[i]];
    /* keep: shows by W_END, and not already at the observation unless it is known */
    int H = 0;
    for (int i = 0; i < H0; i++) {
        double tt = F->t_trig[i];
        int k = tt - tt == 0.0 && tt <= w_end + 1e-9 &&
                (tt >= FS_STEP - 1e-9 || hz->kind[i] == FS_HZ_KNOWN ||
                 (hz->kind[i] == FS_HZ_OBJECT && hz->t_exist[i] == -INFINITY));
        if (k) {
            hz_copy(&F->fut, H, hz, i);
            F->t_trig[H] = tt;           /* H <= i: the kept ones move down in order */
            H++;
        }
    }
    F->fut.n = H;
    if (H == 0) return 0;
    R->n_futures = H;

    /* 2) the futures, with the network driving every 10 ms from the trigger on */
    struct fs_rng rng;
    fs_rng_seed(&rng, (uint64_t)((long)(in->t_obs * 1000.0) + 7));
    for (int i = 0; i < H; i++) {
        memcpy(F->X[i], F->nx[0], sizeof(double) * NX);
        F->t_first[i] = NAN;
        F->seg_j[i] = 0;
        F->last_t[i] = -INFINITY;
        F->last_x[i] = F->last_y[i] = 0.0;
        F->mprev[i] = 0;
    }
    struct fut_ctx fc = {F, in, R, 0, known, known, 0.0, kappa, mu};
    for (int j = 0; j < J1; j++) {
        double tau = (double)j * FS_STEP;
        fc.j = j;
        fc.tau = tau;
        pool_run(F->pool, fut_sense_rows, &fc, WORK_BLOCKS);
        int slot = j % FS_NWIN;
        memcpy(F->h_has[slot], F->has, (size_t)H);
        memcpy(F->h_x[slot], F->fx, sizeof(double) * (size_t)H);
        memcpy(F->h_ylo[slot], F->fylo, sizeof(double) * (size_t)H);
        memcpy(F->h_yhi[slot], F->fyhi, sizeof(double) * (size_t)H);
        memcpy(F->h_rho[slot], F->frho, sizeof(double) * (size_t)H);
        /* training samples: reacting futures with a hazard return, from the reflex's publication on */
        if (tau >= lf - 1e-9) {
            int k5 = j - k_hist > 0 ? j - k_hist : 0, s0 = F->nsamp, ns = 0;
            for (int i = 0; i < H; i++) {
                if (!(F->react[i] && F->has[i])) continue;
                if (s0 + ns >= FS_MAX_SAMPLES) return -1;
                double *z = F->Z[s0 + ns];
                /* the 50 ms window of this segment: the oldest step at which the hazard showed, and the mean
                   of its radial speed over the steps at which it showed (np.nanmean: in step order) */
                int q0 = -1, cnt = 0;
                double tot = 0.0;
                for (int r = k5; r <= j; r++) {
                    int sl = r % FS_NWIN, wh = F->h_has[sl][i] && r >= F->seg_j[i];
                    if (wh && q0 < 0) q0 = r;
                    tot += wh ? F->h_rho[sl][i] : 0.0;
                    cnt += wh;
                }
                if (q0 < 0) q0 = k5;
                int sq = q0 % FS_NWIN;
                z[0] = F->fx[i];
                z[1] = F->fylo[i];
                z[2] = F->fyhi[i];
                z[3] = F->frho[i];
                z[4] = tot / (double)cnt;                          /* rho50, before its noise */
                z[5] = F->fylo[i] - F->h_ylo[sq][i];
                z[6] = F->fyhi[i] - F->h_yhi[sq][i];
                z[7] = F->fx[i] - F->h_x[sq][i];
                z[8] = F->fnz[i];
                /* ticks = np.clip((tau - t_first) / 0.001 + 1, 1, 51), kept in Y until the noise is drawn */
                F->Y[s0 + ns][0] = np_clip((tau - F->t_first[i]) / 0.001 + 1, 1, 51);
                F->Y[s0 + ns][1] = (double)i;
                ns++;
            }
            /* the noise, in the reference's order: x, rho, rho50, dx; then the targets u - nu[j] */
            for (int s = 0; s < ns; s++) F->Z[s0 + s][0] = F->Z[s0 + s][0] + fs_rng_normal(&rng, 0.0, 0.03);
            for (int s = 0; s < ns; s++)
                F->Z[s0 + s][3] = F->Z[s0 + s][3] + fs_rng_normal(&rng, 0.0, 0.1) / fs_sqrt(F->Z[s0 + s][8]);
            for (int s = 0; s < ns; s++)
                F->Z[s0 + s][4] =
                    F->Z[s0 + s][4] + fs_rng_normal(&rng, 0.0, 0.1) / fs_sqrt(F->Z[s0 + s][8] * F->Y[s0 + s][0]);
            for (int s = 0; s < ns; s++) F->Z[s0 + s][7] = F->Z[s0 + s][7] + fs_rng_normal(&rng, 0.0, 0.04);
            for (int s = 0; s < ns; s++) {
                int i = (int)F->Y[s0 + s][1];
                F->Y[s0 + s][0] = F->u[i][0] - F->nu[j][0];
                F->Y[s0 + s][1] = F->u[i][1] - F->nu[j][1];
            }
            F->nsamp = s0 + ns;
        }
        pool_run(F->pool, fut_advance_rows, &fc, WORK_BLOCKS);
    }
    R->n_samples = F->nsamp;
    return 0;
}

/* ------------------------------------------------------------------ 5: the fit */

struct fit_ctx {
    struct fs_foresee *F;
    const double (*Z)[FS_NF];
    const double (*Y)[2];
    int N;
    const double *mu, *sd;
};

/* block b's samples: their part of Phi'Phi (upper triangle) and Phi'Y, and the standardised features'
   smallest and largest values */
static void fit_rows(void *vctx, int b)
{
    const struct fit_ctx *c = vctx;
    struct fs_foresee *F = c->F;
    double (*G)[FS_RX_NW] = F->G[b], (*B)[2] = F->B[b], phi[FS_RX_NW], zs[FS_NF];
    int a, e;
    block_rows(c->N, b, FS_FIT_BLOCKS, &a, &e);
    memset(G, 0, sizeof F->G[b]);
    memset(B, 0, sizeof F->B[b]);
    for (int k = 0; k < FS_NF; k++) {
        F->zmin[b][k] = INFINITY;
        F->zmax[b][k] = -INFINITY;
    }
    for (int s = a; s < e; s++) {
        /* Zs = (Z - mu) / sd; Hd = np.tanh(Zs @ A_ELM + B_ELM); Phi = np.hstack([Hd, Zs, 1]) */
        for (int k = 0; k < FS_NF; k++) {
            zs[k] = (c->Z[s][k] - c->mu[k]) / c->sd[k];
            F->zmin[b][k] = fs_nmin(F->zmin[b][k], zs[k]);
            F->zmax[b][k] = fs_nmax(F->zmax[b][k], zs[k]);
        }
        double acc[FS_NH];
        for (int h = 0; h < FS_NH; h++) acc[h] = 0.0;
        for (int k = 0; k < FS_NF; k++)
            for (int h = 0; h < FS_NH; h++) acc[h] += zs[k] * FS_A_ELM[k][h];
        for (int h = 0; h < FS_NH; h++) acc[h] = acc[h] + FS_B_ELM[h];
        fs_tanh_n(acc, phi, FS_NH);
        for (int k = 0; k < FS_NF; k++) phi[FS_NH + k] = zs[k];
        phi[FS_RX_NW - 1] = 1.0;
        for (int i = 0; i < FS_RX_NW; i++) {
            double p = phi[i];
            for (int k = i; k < FS_RX_NW; k++) G[i][k] += p * phi[k];
            B[i][0] += p * c->Y[s][0];
            B[i][1] += p * c->Y[s][1];
        }
    }
}

/* Gaussian elimination with partial pivoting: A x = B for the two right-hand sides; 0, or -1 if singular */
static int solve(double A[FS_RX_NW][FS_RX_NW], double B[FS_RX_NW][2])
{
    for (int c = 0; c < FS_RX_NW; c++) {
        int p = c;
        for (int r = c + 1; r < FS_RX_NW; r++)
            if (fs_abs(A[r][c]) > fs_abs(A[p][c])) p = r;
        if (!(A[p][c] != 0.0)) return -1;
        if (p != c) {
            for (int k = 0; k < FS_RX_NW; k++) {
                double v = A[c][k];
                A[c][k] = A[p][k];
                A[p][k] = v;
            }
            for (int k = 0; k < 2; k++) {
                double v = B[c][k];
                B[c][k] = B[p][k];
                B[p][k] = v;
            }
        }
        for (int r = c + 1; r < FS_RX_NW; r++) {
            double f = A[r][c] / A[c][c];
            for (int k = c; k < FS_RX_NW; k++) A[r][k] -= f * A[c][k];
            for (int k = 0; k < 2; k++) B[r][k] -= f * B[c][k];
        }
    }
    for (int c = FS_RX_NW - 1; c >= 0; c--)
        for (int k = 0; k < 2; k++) {
            double v = B[c][k];
            for (int m = c + 1; m < FS_RX_NW; m++) v -= A[c][m] * B[m][k];
            B[c][k] = v / A[c][c];
        }
    return 0;
}

int fs_foresee_fit(struct fs_foresee *F, const double (*Z)[FS_NF], const double (*Y)[2], int N, struct fs_reflex *R)
{
    double mu[FS_NF], sd[FS_NF], lo[FS_NF], hi[FS_NF];
    R->has_model = 0;
    if (N < 1) return -1;
    /* mu = Z.mean(0); sd = Z.std(0): the columns summed row by row */
    for (int k = 0; k < FS_NF; k++) {
        double t = 0.0;
        for (int s = 0; s < N; s++) t += Z[s][k];
        mu[k] = t / (double)N;
    }
    for (int k = 0; k < FS_NF; k++) {
        double t = 0.0;
        for (int s = 0; s < N; s++) {
            double d = Z[s][k] - mu[k];
            t += d * d;
        }
        double v = fs_sqrt(t / (double)N);
        sd[k] = v < 1e-6 ? 1.0 : v;                 /* sd = np.where(sd < 1e-6, 1.0, sd) */
    }
    struct fit_ctx c = {F, Z, Y, N, mu, sd};
    pool_run(F->pool, fit_rows, &c, FS_FIT_BLOCKS);
    /* Phi.T @ Phi + reg (RIDGE on the diagonal, none on the constant), Phi.T @ Y: the blocks in order */
    memset(F->A, 0, sizeof F->A);
    memset(F->Bm, 0, sizeof F->Bm);
    for (int k = 0; k < FS_NF; k++) {
        lo[k] = INFINITY;
        hi[k] = -INFINITY;
    }
    for (int b = 0; b < FS_FIT_BLOCKS; b++) {
        for (int i = 0; i < FS_RX_NW; i++) {
            for (int k = i; k < FS_RX_NW; k++) F->A[i][k] += F->G[b][i][k];
            F->Bm[i][0] += F->B[b][i][0];
            F->Bm[i][1] += F->B[b][i][1];
        }
        for (int k = 0; k < FS_NF; k++) {
            lo[k] = fs_nmin(lo[k], F->zmin[b][k]);
            hi[k] = fs_nmax(hi[k], F->zmax[b][k]);
        }
    }
    for (int i = 0; i < FS_RX_NW; i++)
        for (int k = 0; k < i; k++) F->A[i][k] = F->A[k][i];
    for (int i = 0; i < FS_RX_NW - 1; i++) F->A[i][i] += FS_RIDGE;
    if (solve(F->A, F->Bm) != 0) return -1;
    memcpy(R->W, F->Bm, sizeof R->W);
    memcpy(R->mu_z, mu, sizeof mu);
    memcpy(R->sd, sd, sizeof sd);
    /* R.lo = lo - np.maximum(ENV_MARGIN + ENV_FRAC * w, ENV_ABS / sd), w = hi - lo; R.hi likewise */
    for (int k = 0; k < FS_NF; k++) {
        double w = hi[k] - lo[k], m = fs_nmax(FS_ENV_MARGIN + FS_ENV_FRAC * w, FS_ENV_ABS[k] / sd[k]);
        R->lo[k] = lo[k] - m;
        R->hi[k] = hi[k] + m;
    }
    /* ylo, yhi = Y.min(0), Y.max(0); R.ylo = ylo - OUT_MARGIN * (yhi - ylo); R.yhi = yhi + OUT_MARGIN * (yhi - ylo) */
    for (int k = 0; k < 2; k++) {
        double ymin = Y[0][k], ymax = Y[0][k];
        for (int s = 1; s < N; s++) {
            ymin = fs_nmin(ymin, Y[s][k]);
            ymax = fs_nmax(ymax, Y[s][k]);
        }
        R->ylo[k] = ymin - FS_OUT_MARGIN * (ymax - ymin);
        R->yhi[k] = ymax + FS_OUT_MARGIN * (ymax - ymin);
    }
    R->has_model = 1;
    return 0;
}

int fs_fit_reflex(struct fs_foresee *F, const struct fs_cycle_in *in, struct fs_reflex *R)
{
    if (fs_foresee_drive(F, in, R) != 0) return -1;
    if (fs_foresee_futures(F, in, R) != 0) return -1;
    /* if len(Z) < 30: return R (no model) */
    if (F->nsamp < 30) return 0;
    return fs_foresee_fit(F, (const double (*)[FS_NF])F->Z, (const double (*)[2])F->Y, F->nsamp, R);
}
