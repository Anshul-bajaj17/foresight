/*
 * Reader of build/data/h6_reflex.bin (tools/record_traces.py, _rx_record): one record per cycle of the
 * reference's fit_reflex in the eight runs of REFLEX_RUNS, the scenarios in build/data/h6_scenarios.txt in
 * the runs' order. Little-endian, 8-byte units:
 *
 *   header, 16 int64:  magic, run, cyc, stall_slots, nsched, n, has_o, has_ov, has_known, n_futures,
 *                      n_samples, has_model, has_zy, nzy, has_ay, 0
 *   scalars, 8 double: t_obs, s_abs, ay_meas, kappa, mu (the observation's friction), ov, 0, 0
 *   arrays, double:    o0[18], o_used[18], sched[nsched][3] (tau, u0, u1), nx[n][8], no[n][18], nu[n][2],
 *                      s_plan[n], psi_plan[n], v_plan[n], epsi_plan[n], thr_s[n][72], rhat_s[n][72];
 *                      if has_o: thr_o[n][72], rhat_o[n][72]; if has_known: known[n][2];
 *                      if has_model: W[74][2], mu[9], sd[9], lo[9], hi[9], ylo[2], yhi[2], rmse[2];
 *                      if has_zy: Z[nzy][9], Y[nzy][2]
 */
#ifndef FS_REFLEX_DATA_H
#define FS_REFLEX_DATA_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "foresee.h"
#include "scenario.h"

#define RX_MAGIC 0x3130585253465346ULL
#define RX_RUNS 8

struct rx_rec {
    long run, cyc;
    int stall, nsched, n, has_o, has_ov, has_known, n_futures, n_samples, has_model, has_zy, nzy, has_ay;
    double t_obs, s_abs, ay_meas, kappa, mu, ov;
    const double *o0, *o_used, *sched, *nx, *no, *nu, *s_plan, *psi_plan, *v_plan, *epsi_plan, *thr_s, *rhat_s,
        *thr_o, *rhat_o, *known, *W, *mu_z, *sd, *lo, *hi, *ylo, *yhi, *rmse, *Z, *Y;
};

/* The whole file in memory (malloc: aligned for doubles); NULL on failure */
static inline unsigned char *rx_load(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long sz;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = malloc((size_t)sz + 8);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len = (size_t)sz;
    return buf;
}

/* The record at *off: 1 if one was read (and *off moved past it), 0 at the end, -1 if malformed */
static inline int rx_next(const unsigned char *buf, size_t len, size_t *off, struct rx_rec *r)
{
    int64_t h[16];
    double s[8];
    size_t need, p = *off;
    if (p == len) return 0;
    if (len - p < sizeof h + sizeof s) return -1;
    memcpy(h, buf + p, sizeof h);
    memcpy(s, buf + p + sizeof h, sizeof s);
    if ((uint64_t)h[0] != RX_MAGIC || h[4] < 1 || h[4] > FS_MAX_SCHED || h[5] < 2 || h[5] > FS_RX_MAXN || h[13] < 0 ||
        h[13] > FS_MAX_SAMPLES || h[1] < 0 || h[1] >= RX_RUNS)
        return -1;
    memset(r, 0, sizeof *r);
    r->run = (long)h[1];
    r->cyc = (long)h[2];
    r->stall = (int)h[3];
    r->nsched = (int)h[4];
    r->n = (int)h[5];
    r->has_o = (int)h[6];
    r->has_ov = (int)h[7];
    r->has_known = (int)h[8];
    r->n_futures = (int)h[9];
    r->n_samples = (int)h[10];
    r->has_model = (int)h[11];
    r->has_zy = (int)h[12];
    r->nzy = (int)h[13];
    r->has_ay = (int)h[14];
    r->t_obs = s[0];
    r->s_abs = s[1];
    r->ay_meas = s[2];
    r->kappa = s[3];
    r->mu = s[4];
    r->ov = s[5];
    size_t n = (size_t)r->n;
    need = 18 + 18 + (size_t)r->nsched * 3 + n * (8 + 18 + 2 + 4 + 2 * FS_ZE) + (r->has_o ? n * 2 * FS_ZE : 0) +
           (r->has_known ? n * 2 : 0) + (r->has_model ? FS_RX_NW * 2 + 4 * FS_NF + 6 : 0) +
           (r->has_zy ? (size_t)r->nzy * (FS_NF + 2) : 0);
    p += sizeof h + sizeof s;
    if ((len - p) / 8 < need) return -1;
    const double *d = (const double *)(const void *)(buf + p);
#define TAKE(field, count) (r->field = d, d += (count))
    TAKE(o0, 18);
    TAKE(o_used, 18);
    TAKE(sched, (size_t)r->nsched * 3);
    TAKE(nx, n * 8);
    TAKE(no, n * 18);
    TAKE(nu, n * 2);
    TAKE(s_plan, n);
    TAKE(psi_plan, n);
    TAKE(v_plan, n);
    TAKE(epsi_plan, n);
    TAKE(thr_s, n * FS_ZE);
    TAKE(rhat_s, n * FS_ZE);
    if (r->has_o) {
        TAKE(thr_o, n * FS_ZE);
        TAKE(rhat_o, n * FS_ZE);
    }
    if (r->has_known) TAKE(known, n * 2);
    if (r->has_model) {
        TAKE(W, FS_RX_NW * 2);
        TAKE(mu_z, FS_NF);
        TAKE(sd, FS_NF);
        TAKE(lo, FS_NF);
        TAKE(hi, FS_NF);
        TAKE(ylo, 2);
        TAKE(yhi, 2);
        TAKE(rmse, 2);
    }
    if (r->has_zy) {
        TAKE(Z, (size_t)r->nzy * FS_NF);
        TAKE(Y, (size_t)r->nzy * 2);
    }
#undef TAKE
    *off = p + need * 8;
    return 1;
}

/* The runs' scenarios, in order; 0, or -1 (err says why) */
static inline int rx_scenarios(const char *path, struct fs_scenario scn[RX_RUNS], char *err, size_t nerr)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(err, nerr, "cannot open %.200s", path);
        return -1;
    }
    for (int i = 0; i < RX_RUNS; i++) {
        if (fs_scenario_read(f, &scn[i], err, nerr) != 1) {
            if (err[0] == '\0') snprintf(err, nerr, "%.200s: %d scenarios, expected %d", path, i, RX_RUNS);
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    return 0;
}

/* The cycle's inputs as the reference's Foresight3.cycle passed them */
static inline void rx_cycle_in(const struct rx_rec *r, const struct fs_scenario *scn, struct fs_cycle_in *in)
{
    memset(in, 0, sizeof *in);
    in->t_obs = r->t_obs;
    memcpy(in->o0, r->o0, sizeof in->o0);
    in->s_abs = r->s_abs;
    in->has_ay = r->has_ay;
    in->ay_meas = r->ay_meas;
    in->nsched = r->nsched;
    for (int i = 0; i < r->nsched; i++) {
        in->sched[i].tau = r->sched[3 * i];
        in->sched[i].u[0] = r->sched[3 * i + 1];
        in->sched[i].u[1] = r->sched[3 * i + 2];
    }
    in->stall_slots = r->stall;
    in->nboxes = scn->nboxes;
    in->boxes = (const double (*)[4])scn->boxes;
}

/* The reflex the reference published from this cycle (its thresholds, plan, prediction and fit) */
static inline void rx_to_reflex(const struct rx_rec *r, struct fs_reflex *R)
{
    size_t n = (size_t)r->n;
    memset(R, 0, sizeof *R);
    R->t_obs = r->t_obs;
    R->kappa = r->kappa;
    R->mu = r->mu;
    R->n = r->n;
    R->has_o = r->has_o;
    R->has_ov = r->has_ov;
    R->has_known = r->has_known;
    R->has_model = r->has_model;
    R->n_futures = r->n_futures;
    R->n_samples = r->n_samples;
    R->ov = r->ov;
    memcpy(R->s_plan, r->s_plan, n * sizeof(double));
    memcpy(R->psi_plan, r->psi_plan, n * sizeof(double));
    memcpy(R->v_plan, r->v_plan, n * sizeof(double));
    memcpy(R->epsi_plan, r->epsi_plan, n * sizeof(double));
    memcpy(R->thr_s, r->thr_s, n * FS_ZE * sizeof(double));
    if (r->has_o) memcpy(R->thr_o, r->thr_o, n * FS_ZE * sizeof(double));
    if (r->has_known) memcpy(R->known, r->known, n * 2 * sizeof(double));
    if (r->has_model) {
        memcpy(R->W, r->W, sizeof R->W);
        memcpy(R->mu_z, r->mu_z, sizeof R->mu_z);
        memcpy(R->sd, r->sd, sizeof R->sd);
        memcpy(R->lo, r->lo, sizeof R->lo);
        memcpy(R->hi, r->hi, sizeof R->hi);
        memcpy(R->ylo, r->ylo, sizeof R->ylo);
        memcpy(R->yhi, r->yhi, sizeof R->yhi);
    }
}

/* |c - r| <= tol * max(1, |r|), and the bookkeeping of the largest scaled difference and of the values
   identical bit for bit (NaN equals NaN) */
struct rx_cmp {
    long n, same;
    double worst;
};

static inline int rx_close(struct rx_cmp *c, double got, double ref, double tol)
{
    double scale = ref < 0 ? -ref : ref, d;
    if (scale < 1.0) scale = 1.0;
    c->n++;
    if (got == ref || (got != got && ref != ref)) {
        c->same++;
        return 1;
    }
    d = got - ref;
    if (d < 0) d = -d;
    if (d != d) d = INFINITY;
    if (d / scale > c->worst) c->worst = d / scale;
    return d <= tol * scale;
}

#endif
