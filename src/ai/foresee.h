/*
 * Foresight's AI every 100 ms (fs/reflex.py fit_reflex at dce0abc, with fs/foresight2.py side_slip and
 * nominal): from one observation it
 *
 *   1. predicts its own drive with its own command timing (1.2 s in class kill, 0.5 s elsewhere);
 *   2. computes what the range zones should show along that drive from the street it knows (the parked
 *      cars, the building fronts, the oncoming car), as thresholds, and where the object it tracks will
 *      be;
 *   3. imagines futures (a child stepping out of each gap of the parked row, an object appearing in the
 *      lane, the tracked object's possible futures), each from the moment its hazard would first show in
 *      the zones, with the network driving every 10 ms;
 *   4. takes the features the 1 kHz loop would compute at each step of each future, with the loop's
 *      sensor noise, and the targets (the network's command less the held one);
 *   5. fits the reflex: the fixed random layer of 64 tanh units on the standardised features, then ridge
 *      least squares for the two outputs.
 *
 * Arithmetic follows the reference's order (PLAN.md 6.5): NumPy's pairwise sums where it sums a vector,
 * row by row where it reduces a matrix's columns, left to right in its formulas. Its matrix products and
 * its solve are BLAS and LAPACK; here they are one fixed order: each dot product over its inputs first to
 * last, the fit's normal equations as the sum of FS_FIT_BLOCKS fixed blocks of samples added in block
 * order, and Gaussian elimination with partial pivoting. Work is shared among worker threads (PLAN.md
 * decision 13) only where it is the same, bit for bit, whatever the number of threads.
 *
 * All memory is allocated once (fs_foresee_new); a cycle allocates nothing.
 */
#ifndef FS_FORESEE_H
#define FS_FORESEE_H

#include <stdint.h>

#include "fs_const.h"
#include "reflex.h"
#include "scenario.h"
#include "vehicle.h"

#define FS_MAX_SCHED 8                 /* commands already decided (the held one and those pending) */
#define FS_MAX_HZ 16384                /* imagined hazards (at most 9 gaps x 1,188 children + 315 others) */
#define FS_MAX_SAMPLES 262144          /* training samples (at most 18 steps x the futures) */
#define FS_MAX_BX (FS_MAX_CARS + 8)    /* the street's boxes */
#define FS_FIT_BLOCKS 16               /* fixed blocks of the fit's sums (PLAN.md decision 13) */
#define FS_MAX_THREADS 8
#define FS_NWIN 6                      /* steps in the features' 50 ms window (j - 5 to j) */

struct fs_sched_cmd {
    double tau;                        /* time relative to the observation */
    double u[2];
};

/* One cycle's inputs: what Foresight3.cycle passes to fit_reflex */
struct fs_cycle_in {
    double t_obs;
    double o0[NOBS];                   /* the observation (m.obs) */
    double s_abs;                      /* the vehicle's s, as the perception places it (m.s) */
    int has_ay;
    double ay_meas;                    /* the IMU's lateral acceleration (m.ay) */
    int nsched;
    struct fs_sched_cmd sched[FS_MAX_SCHED];
    int stall_slots;                   /* cfg.stall_slots: the scenario has a kill (fs_stall_slots) */
    int nboxes;
    const double (*boxes)[4];          /* scene_boxes(scn): x0 x1 y0 y1 */
};

/* cfg.stall_slots for a scenario (fs/run.py: scn.get('kill') is not None): the drive predicted to 1.2 s and the
   street's thresholds past 0.4 s are computed only in scenarios with a scripted kill, as in the reference, which
   leaves them out elsewhere to save host time. They serve the loop once the AI is late; the thresholds past row 41
   are also read by the imagined futures (lookup2(), when a future has gone farther than the drive planned for
   0.41 s), so leaving them out changes the fit in some cycles. A test build compiled with -DFS_TEST_ALL_ROWS
   computes them in every scenario (make equiv-allrows, PLAN.md decision 60); no other build defines it. */
static inline int fs_stall_slots(int has_kill)
{
#ifdef FS_TEST_ALL_ROWS
    (void)has_kill;
    return 1;
#else
    return has_kill;
#endif
}

enum { FS_HZ_CHILD, FS_HZ_OBJECT, FS_HZ_KNOWN };

/* Imagined hazards (reflex.Hz), one per future, as arrays */
struct fs_hz {
    int n;
    double x[FS_MAX_HZ], y[FS_MAX_HZ], ux[FS_MAX_HZ], uy[FS_MAX_HZ], v[FS_MAX_HZ], vmax[FS_MAX_HZ],
        acc[FS_MAX_HZ], t_start[FS_MAX_HZ], left[FS_MAX_HZ], t_dec[FS_MAX_HZ], t_exist[FS_MAX_HZ],
        rad[FS_MAX_HZ], v0[FS_MAX_HZ];
    unsigned char kind[FS_MAX_HZ], started[FS_MAX_HZ];
    int twin[FS_MAX_HZ];
};

struct fs_pool;                        /* the worker threads (foresee.c) */

struct fs_foresee {
    struct fs_pool *pool;

    /* 1, 2: the drive and the thresholds (fs_foresee_drive) */
    double o_used[NOBS];               /* the observation with the side-slip estimate */
    int n, nthr;                       /* rows; rows with the street's thresholds */
    double nx[FS_RX_MAXN][NX], no[FS_RX_MAXN][NOBS], nu[FS_RX_MAXN][2];
    double sx[FS_RX_MAXN], sy[FS_RX_MAXN], ps[FS_RX_MAXN];
    int has_rhat_o;
    double rhat_s[FS_RX_MAXN][FS_ZE], rhat_o[FS_RX_MAXN][FS_ZE];
    double rhat60[FS_RX_MAXN][FS_ZN], thr60[FS_RX_MAXN][FS_ZN];
    int nbx;
    double bx[FS_MAX_BX][4];
    double r9[FS_RX_MAXN][9][FS_ZE];   /* the street's ranges over the pose uncertainty */
    double ro9[FS_RX_MAXN][9][FS_ZE];  /* the oncoming car's */
    double fr[FS_RX_MAXN];             /* the oncoming car's front by row */
    double lo9[FS_RX_MAXN][FS_ZE];     /* the smallest range over the poses */

    /* 3, 4: the futures and their samples (fs_foresee_futures) */
    struct fs_hz hz, probe, fut;
    int pidx[FS_MAX_HZ];
    double t_trig[FS_MAX_HZ], tp[FS_MAX_HZ];
    uint64_t pmov[FS_MAX_HZ];
    unsigned char hit[FS_MAX_HZ];
    double X[FS_MAX_HZ][NX];
    double t_first[FS_MAX_HZ], last_t[FS_MAX_HZ], last_x[FS_MAX_HZ], last_y[FS_MAX_HZ];
    int seg_j[FS_MAX_HZ];
    uint64_t mprev[FS_MAX_HZ];
    unsigned char has[FS_MAX_HZ], react[FS_MAX_HZ], inidx[FS_MAX_HZ];
    double fx[FS_MAX_HZ], fylo[FS_MAX_HZ], fyhi[FS_MAX_HZ], frho[FS_MAX_HZ], fnz[FS_MAX_HZ];
    double u[FS_MAX_HZ][2];
    unsigned char h_has[FS_NWIN][FS_MAX_HZ];        /* the last 6 steps (a ring by step) */
    double h_x[FS_NWIN][FS_MAX_HZ], h_ylo[FS_NWIN][FS_MAX_HZ], h_yhi[FS_NWIN][FS_MAX_HZ],
        h_rho[FS_NWIN][FS_MAX_HZ];
    int nsamp;
    double Z[FS_MAX_SAMPLES][FS_NF];
    double Y[FS_MAX_SAMPLES][2];

    /* 5: the fit (fs_foresee_fit) */
    double G[FS_FIT_BLOCKS][FS_RX_NW][FS_RX_NW], B[FS_FIT_BLOCKS][FS_RX_NW][2];
    double zmin[FS_FIT_BLOCKS][FS_NF], zmax[FS_FIT_BLOCKS][FS_NF];
    double A[FS_RX_NW][FS_RX_NW], Bm[FS_RX_NW][2];
};

/* Allocates the AI's memory (about 40 MB) and starts threads - 1 worker threads; NULL on failure */
struct fs_foresee *fs_foresee_new(int threads);
void fs_foresee_free(struct fs_foresee *F);

/* fit_reflex's parts, in order. Each returns 0, or -1 if an input exceeds a bound of this build (then R
   has no model). */

/* 1, 2: side_slip, nominal, the plan, the street's and the oncoming car's thresholds, the tracked
   object's prediction (R: t_obs to known; F: o_used, nx, no, nu, rhat_s, rhat_o) */
int fs_foresee_drive(struct fs_foresee *F, const struct fs_cycle_in *in, struct fs_reflex *R);

/* 3, 4: the futures and their samples, after fs_foresee_drive (R: n_futures, n_samples; F: Z, Y, nsamp) */
int fs_foresee_futures(struct fs_foresee *F, const struct fs_cycle_in *in, struct fs_reflex *R);

/* 5: _fit on N samples (R: W, mu_z, sd, lo, hi, ylo, yhi, has_model) */
int fs_foresee_fit(struct fs_foresee *F, const double (*Z)[FS_NF], const double (*Y)[2], int N, struct fs_reflex *R);

/* fit_reflex: all of it (a model only from 30 samples) */
int fs_fit_reflex(struct fs_foresee *F, const struct fs_cycle_in *in, struct fs_reflex *R);

#endif
