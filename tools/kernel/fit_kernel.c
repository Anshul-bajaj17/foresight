/*
 * fit_kernel: the multiply-adds of one reflex fit, timed (PLAN.md decision 6: "before porting, time a C
 * kernel with the same multiply-add count as one fit on QEMU").
 *
 * One fit of the Python reference (feasibility/fs/reflex.py, fit_reflex, at dce0abc) runs:
 *   - the network (18 inputs, two hidden layers of 96 tanh units, 2 outputs) on `rows` imagined inputs,
 *     in batches of about 520 (34 calls a fit): 18*96 + 96*96 + 96*2 = 11,136 multiply-adds and 192 tanh
 *     per row;
 *   - the fit itself (`_fit`) on `samples` samples of 9 inputs: the fixed random layer (9 x 64, tanh),
 *     the normal equations of the 74 features (64 + 9 + 1) with 2 targets, and a 74 x 74 solve.
 * Measured on the host on 30 November over 302 fits of five held-out scenarios: rows 17,674 (median),
 * 26,226 (90th percentile), 36,522 (most); samples 10,763, 18,803, 28,841. Those are the presets.
 *
 * It does not do the fit's geometry (casting the imagined hazards into the zones, the street thresholds,
 * the vehicle model of the imagined futures), which is most of the Python reference's time but few
 * multiply-adds; the real AI's work per cycle is measured on the port itself (M3).
 *
 * tanh is the port's own, not the C library's: at first the copy of musl's, since 30 November (PLAN.md
 * decision 17) the port of NumPy's float64 tanh in src/math/np_tanh.c. So the kernel times this project's
 * code only, and the host and QNX builds can be compared by the checksum they print.
 *
 * Float64 throughout. Each dot product is summed in one fixed order (over the inputs, first to last);
 * the loops are arranged so a compiler may vectorise across outputs without changing that order. With
 * threads (decision 6a), rows and samples are cut into FK_BLOCKS fixed blocks whatever the number of
 * threads, and the blocks' partial normal equations are added in block order, so the result is the
 * same, bit for bit, for any number of threads; the checksum printed shows it. The checksum is a 64-bit
 * FNV-1a hash of the bits of every output (the network's on every row, and the solution), so any change
 * in any bit shows (until 30 November it was a sum of the outputs, which can hide a change in the last bit).
 *
 *   fit_kernel [-t threads] [-n repeats] [-r rows] [-s samples] [-p p50|p90|max] [-c]
 *
 * Prints one line per size: the times of one whole fit (minimum, median, maximum over the repeats) and
 * the checksum. It measures this kernel only. With -c it does one fit per size and prints the checksum
 * alone, with no time (to show that another build computes the same bits).
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fs_math.h"

#define NI 18
#define NH 96
#define NO 2
#define NF 9
#define NE 64
#define NP (NE + NF + 1)
#define BATCH 520
#define FK_BLOCKS 16
#define MAX_THREADS 8

static double W1[NI][NH], B1[NH], W2[NH][NH], B2[NH], W3[NH][NO], B3[NO];
static double A_ELM[NF][NE], B_ELM[NE];

struct job {
    int rows, samples;
    const double *x;      /* rows x NI */
    double *y;            /* rows x NO */
    const double *z;      /* samples x NF, already standardised */
    const double *t;      /* samples x NO */
    double (*G)[NP][NP];  /* FK_BLOCKS partial Phi'Phi */
    double (*R)[NP][NO];  /* FK_BLOCKS partial Phi'Y */
};

struct worker {
    struct job *job;
    int first, step;      /* blocks first, first + step, ... */
};

static uint64_t rng_state = 0x9E3779B97F4A7C15u;
static double urand(void)   /* xorshift64*, in [-1, 1); only to fill the inputs */
{
    rng_state ^= rng_state >> 12;
    rng_state ^= rng_state << 25;
    rng_state ^= rng_state >> 27;
    return (double)((rng_state * 2685821657736338717u) >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

static void net_rows(const double *x, double *y, int n)
{
    double h1[NH], h2[NH], acc[NH];
    for (int r = 0; r < n; r++) {
        const double *xr = x + (size_t)r * NI;
        memset(acc, 0, sizeof acc);
        for (int k = 0; k < NI; k++)
            for (int j = 0; j < NH; j++) acc[j] += xr[k] * W1[k][j];
        for (int j = 0; j < NH; j++) h1[j] = fs_tanh(acc[j] + B1[j]);
        memset(acc, 0, sizeof acc);
        for (int k = 0; k < NH; k++)
            for (int j = 0; j < NH; j++) acc[j] += h1[k] * W2[k][j];
        for (int j = 0; j < NH; j++) h2[j] = fs_tanh(acc[j] + B2[j]);
        double o0 = 0.0, o1 = 0.0;
        for (int k = 0; k < NH; k++) {
            o0 += h2[k] * W3[k][0];
            o1 += h2[k] * W3[k][1];
        }
        y[(size_t)r * NO] = o0 + B3[0];
        y[(size_t)r * NO + 1] = o1 + B3[1];
    }
}

static void fit_block(const double *z, const double *t, int n, double G[NP][NP], double R[NP][NO])
{
    double phi[NP], acc[NE];
    memset(G, 0, sizeof(double) * NP * NP);
    memset(R, 0, sizeof(double) * NP * NO);
    for (int s = 0; s < n; s++) {
        const double *zs = z + (size_t)s * NF;
        memset(acc, 0, sizeof acc);
        for (int k = 0; k < NF; k++)
            for (int j = 0; j < NE; j++) acc[j] += zs[k] * A_ELM[k][j];
        for (int j = 0; j < NE; j++) phi[j] = fs_tanh(acc[j] + B_ELM[j]);
        for (int k = 0; k < NF; k++) phi[NE + k] = zs[k];
        phi[NP - 1] = 1.0;
        for (int i = 0; i < NP; i++) {
            double p = phi[i];
            for (int j = 0; j < NP; j++) G[i][j] += p * phi[j];
            R[i][0] += p * t[(size_t)s * NO];
            R[i][1] += p * t[(size_t)s * NO + 1];
        }
    }
}

static void *work(void *arg)
{
    struct worker *w = arg;
    struct job *jb = w->job;
    for (int b = w->first; b < FK_BLOCKS; b += w->step) {
        /* rows of block b, in batches as the reference calls the network */
        int r0 = (int)((long)jb->rows * b / FK_BLOCKS), r1 = (int)((long)jb->rows * (b + 1) / FK_BLOCKS);
        for (int r = r0; r < r1; r += BATCH) {
            int n = r1 - r < BATCH ? r1 - r : BATCH;
            net_rows(jb->x + (size_t)r * NI, jb->y + (size_t)r * NO, n);
        }
        int s0 = (int)((long)jb->samples * b / FK_BLOCKS), s1 = (int)((long)jb->samples * (b + 1) / FK_BLOCKS);
        fit_block(jb->z + (size_t)s0 * NF, jb->t + (size_t)s0 * NO, s1 - s0, jb->G[b], jb->R[b]);
    }
    return NULL;
}

/* Gaussian elimination with partial pivoting on A (NP x NP), right-hand sides B (NP x NO). */
static int solve(double A[NP][NP], double B[NP][NO])
{
    for (int c = 0; c < NP; c++) {
        int p = c;
        for (int r = c + 1; r < NP; r++)
            if (fabs(A[r][c]) > fabs(A[p][c])) p = r;
        if (A[p][c] == 0.0) return -1;
        if (p != c) {
            for (int j = 0; j < NP; j++) { double v = A[c][j]; A[c][j] = A[p][j]; A[p][j] = v; }
            for (int j = 0; j < NO; j++) { double v = B[c][j]; B[c][j] = B[p][j]; B[p][j] = v; }
        }
        for (int r = c + 1; r < NP; r++) {
            double f = A[r][c] / A[c][c];
            for (int j = c; j < NP; j++) A[r][j] -= f * A[c][j];
            for (int j = 0; j < NO; j++) B[r][j] -= f * B[c][j];
        }
    }
    for (int c = NP - 1; c >= 0; c--)
        for (int j = 0; j < NO; j++) {
            double v = B[c][j];
            for (int k = c + 1; k < NP; k++) v -= A[c][k] * B[k][j];
            B[c][j] = v / A[c][c];
        }
    return 0;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* FNV-1a, 64 bits, over the bytes of the doubles' representations (little-endian on x86_64) */
static uint64_t fnv(uint64_t h, const double *v, size_t n)
{
    const unsigned char *p = (const unsigned char *)v;
    for (size_t i = 0; i < n * sizeof(double); i++) {
        h ^= p[i];
        h *= 0x100000001b3u;
    }
    return h;
}

/* One whole fit with `threads` threads; returns its time in seconds, and the checksum. */
static double one_fit(struct job *jb, int threads, uint64_t *checksum)
{
    pthread_t th[MAX_THREADS];
    struct worker wk[MAX_THREADS];
    static double A[NP][NP], Bm[NP][NO];
    double t0 = now_s();
    for (int i = 0; i < threads; i++) {
        wk[i].job = jb;
        wk[i].first = i;
        wk[i].step = threads;
        if (i > 0) pthread_create(&th[i], NULL, work, &wk[i]);
    }
    work(&wk[0]);
    for (int i = 1; i < threads; i++) pthread_join(th[i], NULL);
    /* the blocks' partial sums, added in block order */
    memset(A, 0, sizeof A);
    memset(Bm, 0, sizeof Bm);
    for (int b = 0; b < FK_BLOCKS; b++)
        for (int i = 0; i < NP; i++) {
            for (int j = 0; j < NP; j++) A[i][j] += jb->G[b][i][j];
            for (int j = 0; j < NO; j++) Bm[i][j] += jb->R[b][i][j];
        }
    for (int i = 0; i < NP - 1; i++) A[i][i] += 1e-3;   /* ridge; none on the constant, as the reference */
    if (solve(A, Bm) != 0) { fprintf(stderr, "singular\n"); exit(2); }
    double dt = now_s() - t0;
    uint64_t cs = 0xcbf29ce484222325u;
    cs = fnv(cs, jb->y, (size_t)jb->rows * NO);
    cs = fnv(cs, &Bm[0][0], (size_t)NP * NO);
    *checksum = cs;
    return dt;
}

int main(int argc, char **argv)
{
    int threads = 1, repeats = 30, rows = 0, samples = 0, checksum_only = 0;
    const char *preset = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-t") && i + 1 < argc) threads = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) repeats = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-r") && i + 1 < argc) rows = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) samples = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-p") && i + 1 < argc) preset = argv[++i];
        else if (!strcmp(argv[i], "-c")) checksum_only = 1;
        else { fprintf(stderr, "usage: fit_kernel [-t threads] [-n repeats] [-r rows] [-s samples] [-p p50|p90|max] [-c]\n"); return 2; }
    }
    if (threads < 1 || threads > MAX_THREADS || repeats < 1) { fprintf(stderr, "bad -t or -n\n"); return 2; }
    struct { const char *name; int rows, samples; } sizes[3] = {
        { "p50", 17674, 10763 }, { "p90", 26226, 18803 }, { "max", 36522, 28841 } };
    int first = 0, last = 2;
    if (rows > 0 && samples > 0) { sizes[0].name = "given"; sizes[0].rows = rows; sizes[0].samples = samples; last = 0; }
    else if (preset) {
        for (first = 0; first < 3 && strcmp(sizes[first].name, preset); first++) {}
        if (first == 3) { fprintf(stderr, "unknown preset\n"); return 2; }
        last = first;
    }

    /* weights and inputs: fixed pseudo-random values of a sensible size (the work does not depend on them) */
    for (int k = 0; k < NI; k++) for (int j = 0; j < NH; j++) W1[k][j] = urand() * 0.3;
    for (int k = 0; k < NH; k++) for (int j = 0; j < NH; j++) W2[k][j] = urand() * 0.15;
    for (int k = 0; k < NH; k++) for (int j = 0; j < NO; j++) W3[k][j] = urand() * 0.15;
    for (int j = 0; j < NH; j++) { B1[j] = urand() * 0.1; B2[j] = urand() * 0.1; }
    B3[0] = B3[1] = 0.0;
    for (int k = 0; k < NF; k++) for (int j = 0; j < NE; j++) A_ELM[k][j] = urand() / 3.0;
    for (int j = 0; j < NE; j++) B_ELM[j] = urand();

    int maxr = sizes[last].rows > sizes[first].rows ? sizes[last].rows : sizes[first].rows;
    int maxs = sizes[last].samples > sizes[first].samples ? sizes[last].samples : sizes[first].samples;
    for (int i = first; i <= last; i++) {
        if (sizes[i].rows > maxr) maxr = sizes[i].rows;
        if (sizes[i].samples > maxs) maxs = sizes[i].samples;
    }
    struct job jb;
    double *x = malloc(sizeof(double) * (size_t)maxr * NI), *y = malloc(sizeof(double) * (size_t)maxr * NO);
    double *z = malloc(sizeof(double) * (size_t)maxs * NF), *t = malloc(sizeof(double) * (size_t)maxs * NO);
    jb.G = malloc(sizeof(double) * FK_BLOCKS * NP * NP);
    jb.R = malloc(sizeof(double) * FK_BLOCKS * NP * NO);
    double *times = malloc(sizeof(double) * (size_t)repeats);
    if (!x || !y || !z || !t || !jb.G || !jb.R || !times) { fprintf(stderr, "out of memory\n"); return 2; }
    for (long i = 0; i < (long)maxr * NI; i++) x[i] = urand();
    for (long i = 0; i < (long)maxs * NF; i++) z[i] = urand() * 1.5;
    for (long i = 0; i < (long)maxs * NO; i++) t[i] = urand() * 0.5;
    jb.x = x; jb.y = y; jb.z = z; jb.t = t;

#ifdef __AVX2__
    const char *isa = "AVX2";
#else
    const char *isa = "SSE2";
#endif
    if (checksum_only)
        printf("fit_kernel (%s build): %d thread(s), one fit per size, checksums only\n", isa, threads);
    else
        printf("fit_kernel (%s build): %d thread(s), %d repeats; per row %d multiply-adds and %d tanh; per sample %d + %d multiply-adds and %d tanh\n",
               isa, threads, repeats, NI * NH + NH * NH + NH * NO, 2 * NH, NF * NE, NP * NP + NP * NO, NE);
    for (int i = first; i <= last; i++) {
        jb.rows = sizes[i].rows;
        jb.samples = sizes[i].samples;
        uint64_t cs = 0, cs0 = 0;
        (void)one_fit(&jb, threads, &cs0);   /* warm-up */
        if (checksum_only) {
            printf("size %-5s rows %6d samples %6d: checksum %016llx\n", sizes[i].name, jb.rows, jb.samples,
                   (unsigned long long)cs0);
            continue;
        }
        for (int k = 0; k < repeats; k++) {
            times[k] = one_fit(&jb, threads, &cs);
            if (cs != cs0) { fprintf(stderr, "checksum changed between repeats\n"); return 3; }
        }
        qsort(times, (size_t)repeats, sizeof(double), cmp_d);
        double macs = (double)jb.rows * (NI * NH + NH * NH + NH * NO) + (double)jb.samples * (NF * NE + NP * NP + NP * NO);
        printf("size %-5s rows %6d samples %6d: %.0f million multiply-adds, %.2f million tanh; one fit: min %.1f ms, median %.1f ms, max %.1f ms; checksum %016llx\n",
               sizes[i].name, jb.rows, jb.samples, macs / 1e6, ((double)jb.rows * 2 * NH + (double)jb.samples * NE) / 1e6,
               times[0] * 1e3, times[repeats / 2] * 1e3, times[repeats - 1] * 1e3, (unsigned long long)cs);
    }
    return 0;
}
