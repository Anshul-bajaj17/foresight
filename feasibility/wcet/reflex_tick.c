/* The reflex's 1 kHz step in C, for its fixed worst-case evaluation time (Foresight v2).
 *
 * The work of fs/reflex.py (Foresight3._fast) on its longest path, with fixed sizes: the
 * thresholds of the 60 zones (street by distance, oncoming car by time, both shifted by the
 * heading offset), the zone deviation counters, the motion test (each zone's own radial speed,
 * smoothed, and its counters), the hazard (nearest hazard zone and up to 12 zones either side),
 * its snapshot, the 50 ms history (51 ticks), standardising and clipping the 9 inputs, the
 * envelope check, the in-path test, the reflex itself (64 tanh units, 2 outputs) and the output
 * limits. Every loop has a fixed bound, so the worst case is the case where every bound is
 * reached: all 60 zones are hazard zones, the hazard spans 25 zones, the history is full, the
 * envelope check passes (so the reflex is evaluated). The program prints the hazard width and
 * history length its timed tick reached.
 *
 * The other paths stop earlier: no hazard (the AI's command), outside the envelope (the
 * tracked-object test, a few comparisons, then the AI's command or full braking), the AI late
 * (the controlled stop; full braking for a hazard in the path). Left out here: the history's
 * restart on a jump or a gap (three comparisons) and the bookkeeping that only measures (event
 * logs, the agreement with the network).
 *
 * This measures the step on the host PC (x86-64, gcc -O2), not on QNX and not on any target:
 * it states the bound in operations and shows its order of magnitude in time.
 *
 *     gcc -O2 -o reflex_tick reflex_tick.c -lm && ./reflex_tick
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ZN 60
#define NEXT 6
#define ZE (ZN + 2 * NEXT)
#define NJ 120          /* steps of 10 ms of the predicted drive */
#define NF 9
#define NH 64
#define NHIST 51        /* 50 ms of 1 ms ticks */
#define CLW 12
#define DEV_N 3
#define DEV_OFF 10

typedef struct {
    float thr_s[NJ][ZE], thr_o[NJ][ZE], s_plan[NJ], psi_plan[NJ], epsi_plan[NJ], ov;
    float mu[NF], sd[NF], lo[NF], hi[NF];
    float A[NF][NH], b[NH], W[NH + NF + 1][2], ylo[2], yhi[2];
} Reflex;

typedef struct {
    int devcnt[ZN], abovecnt[ZN], movcnt[ZN], movoff[ZN];
    float rho_ema[ZN], zr_prev[ZN];
    float hx[NHIST], hylo[NHIST], hyhi[NHIST], hrho[NHIST];
    int hhas[NHIST], head;
} LoopState;

static float zcen[ZN], zecen0, dz, sin_e[ZN + 1], cos_c[ZN], sin_c[ZN];
static int g_nz, g_nhist;           /* the last tick's hazard width and history length (for the check) */
static const int env_idx[5] = {0, 1, 2, 3, 4};

/* one tick; returns the mode (0: no hazard, 1: reflex) and writes the command */
static int tick(const Reflex *R, LoopState *L, const float *zr, const float *zv, float vw,
                float s_dr, float tau, float psi_dr, const float *u_hold, float *u)
{
    /* the plan index by distance (binary search over NJ) and by time */
    int lo_i = 0, hi_i = NJ - 1;
    while (lo_i < hi_i) {                       /* at most 7 iterations for NJ = 120 */
        int m = (lo_i + hi_i + 1) / 2;
        if (R->s_plan[m] <= s_dr) lo_i = m; else hi_i = m - 1;
    }
    int js = lo_i, jt = (int)(tau / 0.01f + 0.5f);
    if (jt > NJ - 1) jt = NJ - 1;
    float dpsi = psi_dr - R->psi_plan[jt];
    int dev[ZN], ndev = 0, i0 = -1;
    float r0 = 1e9f;
    for (int i = 0; i < ZN; i++) {
        float pos = (zcen[i] + dpsi - zecen0) / dz;
        int a = (int)floorf(pos), c = (int)ceilf(pos);
        if (a < 0)
            a = 0;
        if (a > ZE - 1)
            a = ZE - 1;
        if (c < 0)
            c = 0;
        if (c > ZE - 1)
            c = ZE - 1;
        float t = fminf(fminf(R->thr_s[js][a], R->thr_s[js][c]), fminf(R->thr_o[jt][a], R->thr_o[jt][c]));
        int below = zr[i] < t;
        if (below) { L->devcnt[i] = L->devcnt[i] + 1 > DEV_N ? DEV_N : L->devcnt[i] + 1; L->abovecnt[i] = 0; }
        else { L->abovecnt[i]++; if (L->devcnt[i] < DEV_N || L->abovecnt[i] >= DEV_OFF) L->devcnt[i] = 0; }
        dev[i] = L->devcnt[i] >= DEV_N;
        /* the motion test: the zone's own radial speed, smoothed over 5 ticks */
        float rz = zv[i] + vw * cos_c[i];
        if (fabsf(zr[i] - L->zr_prev[i]) > 0.5f) L->rho_ema[i] = rz;
        else L->rho_ema[i] += 0.1813f * (rz - L->rho_ema[i]);
        L->zr_prev[i] = zr[i];
        int mnow = fabsf(L->rho_ema[i]) > 0.3f && zr[i] < 35.5f && L->rho_ema[i] > -0.6f * R->ov;
        if (mnow) { L->movcnt[i]++; L->movoff[i] = 0; }
        else { L->movoff[i]++; if (L->movcnt[i] < 3 || L->movoff[i] >= DEV_OFF) L->movcnt[i] = 0; }
        dev[i] = dev[i] || L->movcnt[i] >= 3;
        if (dev[i]) { ndev++; if (zr[i] < r0) { r0 = zr[i]; i0 = i; } }
    }
    if (!ndev) { u[0] = u_hold[0]; u[1] = u_hold[1]; return 0; }
    int lo = i0, hi = i0, gl = 1, gr = 1;
    for (int k = 1; k <= CLW; k++) {
        int il = i0 - k, ir = i0 + k;
        if (gl && il >= 0 && dev[il] && fabsf(zr[il] - r0) < 1.0f) lo = il; else gl = 0;
        if (gr && ir < ZN && dev[ir] && fabsf(zr[ir] - r0) < 1.0f) hi = ir; else gr = 0;
    }
    float x = r0 * cos_c[i0], ylo = r0 * sin_e[lo], yhi = r0 * sin_e[hi + 1 > ZN ? ZN : hi + 1], rho = 0.0f;
    for (int i = lo; i <= hi; i++) rho += zv[i] + vw * cos_c[i];
    rho /= (float)(hi - lo + 1);
    /* the 50 ms history: a ring of NHIST ticks */
    L->head = (L->head + 1) % NHIST;
    L->hx[L->head] = x; L->hylo[L->head] = ylo; L->hyhi[L->head] = yhi; L->hrho[L->head] = rho; L->hhas[L->head] = 1;
    int oldest = -1, n = 0;
    float rs = 0.0f;
    for (int k = NHIST - 1; k >= 0; k--) {      /* from the oldest entry to the newest */
        int q = (L->head + NHIST - k) % NHIST;
        if (L->hhas[q]) { if (oldest < 0) oldest = q; rs += L->hrho[q]; n++; }
    }
    float z[NF] = {x, ylo, yhi, rho, rs / (float)n, ylo - L->hylo[oldest], yhi - L->hyhi[oldest],
                   x - L->hx[oldest], (float)(hi - lo + 1)};
    g_nz = hi - lo + 1;
    g_nhist = n;
    /* in the path: the lateral extent (from the centres of the outer zones) turned into the lane
     * frame overlaps the corridor */
    float psi_l = R->epsi_plan[jt] + dpsi;
    float yl = r0 * sin_c[lo] + (2.1f + x) * psi_l, yh = r0 * sin_c[hi] + (2.1f + x) * psi_l;
    int inpath = yl <= 1.2f && yh >= -1.2f;
    float zs[NF];
    for (int k = 0; k < NF; k++) zs[k] = (z[k] - R->mu[k]) / R->sd[k];
    for (int k = 0; k < 5; k++) {
        int q = env_idx[k];
        if (zs[q] < R->lo[q] || zs[q] > R->hi[q]) { u[0] = u_hold[0]; u[1] = -10.0f; return 2; }
    }
    for (int k = 0; k < NF; k++) zs[k] = fminf(fmaxf(zs[k], R->lo[k]), R->hi[k]);
    float h[NH + NF + 1];
    for (int j = 0; j < NH; j++) {
        float a = R->b[j];
        for (int k = 0; k < NF; k++) a += zs[k] * R->A[k][j];
        h[j] = tanhf(a);
    }
    for (int k = 0; k < NF; k++) h[NH + k] = zs[k];
    h[NH + NF] = 1.0f;
    float d[2] = {0.0f, 0.0f};
    for (int j = 0; j < NH + NF + 1; j++) { d[0] += h[j] * R->W[j][0]; d[1] += h[j] * R->W[j][1]; }
    for (int o = 0; o < 2; o++) d[o] = fminf(fmaxf(d[o], R->ylo[o]), R->yhi[o]);
    float a = inpath ? fminf(u_hold[1] + d[1], u_hold[1]) : u_hold[1];
    u[0] = fminf(fmaxf(u_hold[0] + d[0], -0.5f), 0.5f);
    u[1] = fminf(fmaxf(a, -10.0f), 2.0f);
    return 1;
}

static int cmp_float(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + 1e-9 * t.tv_nsec;
}

int main(void)
{
    dz = (float)(M_PI / 180.0);
    for (int i = 0; i < ZN; i++) { zcen[i] = (float)((-29.5 + i) * M_PI / 180.0); cos_c[i] = cosf(zcen[i]); sin_c[i] = sinf(zcen[i]); }
    for (int i = 0; i <= ZN; i++) sin_e[i] = sinf((float)((-30.0 + i) * M_PI / 180.0));
    zecen0 = zcen[0] - NEXT * dz;
    Reflex *R = calloc(1, sizeof(Reflex));
    LoopState *L = calloc(1, sizeof(LoopState));
    srand(1);
    for (int j = 0; j < NJ; j++) {
        R->s_plan[j] = 0.12f * j; R->psi_plan[j] = 0.0f; R->epsi_plan[j] = 0.0f;
        for (int k = 0; k < ZE; k++) { R->thr_s[j][k] = 39.0f; R->thr_o[j][k] = 39.0f; }
    }
    for (int k = 0; k < NF; k++) { R->mu[k] = 0.0f; R->sd[k] = 1.0f; R->lo[k] = -1e6f; R->hi[k] = 1e6f; }
    for (int k = 0; k < NF; k++) for (int j = 0; j < NH; j++) R->A[k][j] = (float)rand() / RAND_MAX - 0.5f;
    for (int j = 0; j < NH; j++) R->b[j] = (float)rand() / RAND_MAX - 0.5f;
    for (int j = 0; j < NH + NF + 1; j++) { R->W[j][0] = 1e-3f; R->W[j][1] = 1e-2f; }
    R->ylo[0] = -1; R->ylo[1] = -12; R->yhi[0] = 1; R->yhi[1] = 12;
    R->ov = 10.0f;
    float zr[ZN], zv[ZN], u_hold[2] = {0.0f, 0.0f}, u[2];
    /* all 60 zones deviate; the nearest is the middle one and the 12 on either side are within
     * 1 m of it, so the hazard spans 25 zones */
    for (int i = 0; i < ZN; i++) { zr[i] = 10.0f + 0.01f * abs(i - ZN / 2); zv[i] = -10.0f; }
    for (int i = 0; i < ZN; i++) { L->devcnt[i] = DEV_N; L->movcnt[i] = 3; L->zr_prev[i] = zr[i]; }
    for (int q = 0; q < NHIST; q++) L->hhas[q] = 1;
    const int N = 2000000;
    double best = 1e9, sink = 0.0;
    for (int rep = 0; rep < 5; rep++) {
        double t0 = now();
        for (int it = 0; it < N; it++) {
            zr[it % ZN] += 1e-7f;               /* keep the compiler from hoisting the work */
            int m = tick(R, L, zr, zv, 11.0f, 0.5f, 0.15f, 0.001f, u_hold, u);
            sink += u[0] + u[1] + m;
        }
        double dt = (now() - t0) / N;
        if (dt < best) best = dt;
    }
    /* each tick timed on its own: the slowest ticks show the host's interruptions (the host is
     * not a real-time system; these are not bounds) */
    const int M = 1000000;
    float *dts = malloc(sizeof(float) * M);
    for (int it = 0; it < M; it++) {
        zr[it % ZN] += 1e-7f;
        double t0 = now();
        int m = tick(R, L, zr, zv, 11.0f, 0.5f, 0.15f, 0.001f, u_hold, u);
        dts[it] = (float)(now() - t0);
        sink += u[0] + u[1] + m;
    }
    qsort(dts, M, sizeof(float), cmp_float);
    printf("worst-case path (all 60 zones deviate, hazard %d zones, history %d ticks, network evaluated)\n",
           g_nz, g_nhist);
    printf("host PC, gcc -O2: %.0f ns per tick (best of 5 runs of %d ticks; checksum %.3g)\n", best * 1e9, N, sink);
    printf("each of %d ticks timed alone (with the clock reads): median %.0f ns, 99.9%% %.0f ns, slowest %.0f ns\n",
           M, dts[M / 2] * 1e9, dts[(int)(M * 0.999)] * 1e9, dts[M - 1] * 1e9);
    free(dts);
    printf("operations per tick (bound): thresholds 60 x (4 reads, 3 min, shift), deviation and motion counters\n"
           "60 x 2, hazard 60 + 2 x 12, snapshot 25, history 51, envelope 5 x 2 compares, in-path test,\n"
           "reflex %d + %d multiply-adds and %d tanh\n", NF * NH, 2 * (NH + NF + 1), NH);
    free(R);
    free(L);
    return 0;
}
