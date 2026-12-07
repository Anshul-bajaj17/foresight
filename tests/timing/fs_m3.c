/*
 * fs_m3: M3 of PLAN.md 8, the AI's own work per cycle. For foresight: its drive, the street's thresholds,
 * the imagined futures and the fit (fs_fit_reflex), timed on the inputs of every cycle recorded from the
 * reference's closed-loop runs (build/data/h6_reflex.bin, with the runs' scenarios); for the other three
 * vehicles: the command (the network on the cycle's observation).
 *
 * Method (as Trimaran's timing): CLOCK_MONOTONIC, checked first to read in steps of at most 10 us; every
 * cycle timed on its own, repeats times; nearest-rank median, 99th and 99.9th percentiles and maximum; the raw
 * samples written to a file. Each cycle's counts of futures and samples are also compared with the
 * reference's, and its weights with the reference's (within 1e-8 of each output's largest weight), so
 * the times are those of the right computation; and a digest of every cycle's reflex is printed, which the
 * host's build and the target's must share (the same bits).
 *
 * On QNX it sets its thread to the AI's priority (PLAN.md 2.1: 20, round robin) before the worker threads are
 * made, as fs_ai does (decision 13: the workers at the AI's priority).
 *
 *   fs_m3 [-t threads] [-n repeats] [-d data dir] [-o raw samples file] [-p priority]
 *
 * It measures this project's own code only. Results made on QEMU carry the label "Measured on QNX 8.0
 * under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
 */
#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "digest.h"
#include "foresee.h"
#include "net.h"
#include "reflex.h"
#include "reflex_data.h"

#define MAX_REC 2048

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* The clock must read in steps of at most 10 us (checked on successive readings). Nothing about the
   system's clock is printed: the transcript states nothing about how QNX's own software behaves. */
static int clock_fine(void)
{
    double best = 1.0;
    for (int i = 0; i < 200; i++) {
        double a = now_s(), b;
        do b = now_s();
        while (b == a);
        if (b - a < best) best = b - a;
    }
    return best <= 1e-5;
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double dabs(double x)
{
    return x < 0 ? -x : x;
}

static double dmax(double a, double b)
{
    return b > a ? b : a;
}

/* nearest rank: the smallest value with at least p of the samples at or below it (no C library maths: the
   program uses none of the system's maths) */
static double rank(const double *sorted, long n, double p)
{
    double pn = p * (double)n;
    long r = (long)pn;
    if ((double)r < pn) r++;
    if (r < 1) r = 1;
    if (r > n) r = n;
    return sorted[r - 1];
}

static void stats(const char *what, double *v, long n)
{
    qsort(v, (size_t)n, sizeof *v, cmp_d);
    printf("%s: %ld samples; median %.2f ms, 99th %.2f ms, 99.9th %.2f ms, max %.2f ms\n", what, n,
           1e3 * rank(v, n, 0.5), 1e3 * rank(v, n, 0.99), 1e3 * rank(v, n, 0.999), 1e3 * v[n - 1]);
}

int main(int argc, char **argv)
{
    const char *dir = "build/data", *raw = NULL;
    int threads = 4, repeats = 1, prio = 20, opt;
    while ((opt = getopt(argc, argv, "t:n:d:o:p:")) != -1) {
        if (opt == 't') threads = atoi(optarg);
        else if (opt == 'n') repeats = atoi(optarg);
        else if (opt == 'd') dir = optarg;
        else if (opt == 'o') raw = optarg;
        else if (opt == 'p') prio = atoi(optarg);
        else {
            fprintf(stderr, "usage: fs_m3 [-t threads] [-n repeats] [-d dir] [-o raw] [-p priority]\n");
            return 2;
        }
    }
    if (threads < 1 || repeats < 1) return 2;
#ifdef __QNX__
    struct sched_param sp = {.sched_priority = prio};
    if (pthread_setschedparam(pthread_self(), SCHED_RR, &sp) != 0) {
        fprintf(stderr, "fs_m3: cannot run at priority %d\n", prio);
        return 1;
    }
#else
    (void)prio;
#endif
    if (!clock_fine()) {
        fprintf(stderr, "fs_m3: the clock does not read finely enough for this measurement\n");
        return 1;
    }

    char path[512], err[256] = "";
    static struct fs_scenario scn[RX_RUNS];
    snprintf(path, sizeof path, "%s/h6_scenarios.txt", dir);
    if (rx_scenarios(path, scn, err, sizeof err) != 0) {
        fprintf(stderr, "%s\n", err);
        return 2;
    }
    snprintf(path, sizeof path, "%s/h6_reflex.bin", dir);
    size_t len, off = 0;
    unsigned char *buf = rx_load(path, &len);
    if (!buf) {
        perror(path);
        return 2;
    }
    static struct rx_rec recs[MAX_REC];
    long nrec = 0;
    int rc;
    while (nrec < MAX_REC && (rc = rx_next(buf, len, &off, &recs[nrec])) == 1) nrec++;
    struct fs_foresee *F = fs_foresee_new(threads);
    static struct fs_reflex R;
    double *t_cycle = malloc(sizeof(double) * (size_t)(nrec * repeats));
    double *t_cmd = malloc(sizeof(double) * (size_t)(nrec * repeats));
    double *t_drive = malloc(sizeof(double) * (size_t)(nrec * repeats));
    if (!F || !t_cycle || !t_cmd || !t_drive || nrec == 0) {
        fprintf(stderr, "fs_m3: no memory or no cycles\n");
        return 2;
    }
    /* touch the AI's memory once before timing (as fs_ai does at start) */
    memset(F->Z, 0, sizeof F->Z);
    memset(F->Y, 0, sizeof F->Y);
    long ns = 0, counts_same = 0, w_ok = 0, nmodel = 0;
    uint64_t digest = FS_DIGEST_INIT;
    double w_worst = 0.0;
    for (int rep = 0; rep < repeats; rep++) {
        for (long i = 0; i < nrec; i++) {
            const struct rx_rec *r = &recs[i];
            struct fs_cycle_in in;
            double u[2];
            rx_cycle_in(r, &scn[r->run], &in);
            double t0 = now_s();
            fs_net(r->o0, u);
            double t1 = now_s();
            int e1 = fs_foresee_drive(F, &in, &R);
            double t2 = now_s();
            int e2 = e1 == 0 ? fs_foresee_futures(F, &in, &R) : -1;
            int e3 = (e2 == 0 && F->nsamp >= 30) ? fs_foresee_fit(F, (const double (*)[FS_NF])F->Z,
                                                                  (const double (*)[2])F->Y, F->nsamp, &R) : 0;
            double t3 = now_s();
            t_cmd[ns] = t1 - t0;
            t_drive[ns] = t2 - t1;
            t_cycle[ns] = t3 - t1;
            ns++;
            if (rep > 0) continue;
            /* the reflex as published: every field (fs_foresee_drive clears the record first) */
            digest = fs_digest_update(digest, &R, sizeof R);
            int same = e1 == 0 && e2 == 0 && e3 == 0 && R.n_futures == r->n_futures && R.n_samples == r->n_samples &&
                       R.has_model == r->has_model;
            counts_same += same;
            if (same && r->has_model) {
                nmodel++;
                int ok = 1;
                for (int c = 0; c < 2; c++) {
                    double big = 0.0, d = 0.0;
                    for (int k = 0; k < FS_RX_NW; k++) {
                        big = dmax(big, dabs(r->W[k * 2 + c]));
                        d = dmax(d, dabs(R.W[k][c] - r->W[k * 2 + c]));
                    }
                    if (big > 0.0) w_worst = dmax(w_worst, d / big);
                    ok = ok && d <= 1e-8 * big;
                }
                w_ok += ok;
            }
        }
    }
    printf("M3: foresight's AI per cycle (fs_fit_reflex: drive, thresholds, futures, fit), %d worker thread(s), "
           "%ld recorded cycles x %d\n", threads, nrec, repeats);
    printf("check: the reference's counts of futures and samples in %ld of %ld cycles; weights within 1e-8 in "
           "%ld of %ld fits (largest difference %.3g of the output's largest weight)\n",
           counts_same, nrec, w_ok, nmodel, w_worst);
    printf("digest of every cycle's reflex: %016llx\n", (unsigned long long)digest);
    if (raw) {
        FILE *f = fopen(raw, "w");
        if (f) {
            fprintf(f, "# fs_m3 raw samples (s): cycle, drive and thresholds, command; %d thread(s)\n", threads);
            for (long i = 0; i < ns; i++) {
                const struct rx_rec *r = &recs[i % nrec];
                fprintf(f, "%ld %ld %.9f %.9f %.9f\n", r->run, r->cyc, t_cycle[i], t_drive[i], t_cmd[i]);
            }
            fclose(f);
        }
    }
    stats("  the whole cycle", t_cycle, ns);
    stats("  of which the drive and thresholds", t_drive, ns);
    stats("the command (the other vehicles' AI: the network once)", t_cmd, ns);
    fs_foresee_free(F);
    free(buf);
    return counts_same == nrec && w_ok == nmodel ? 0 : 1;
}
