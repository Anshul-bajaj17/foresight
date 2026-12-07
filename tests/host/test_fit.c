/*
 * H8 (PLAN.md 9.1): foresight's AI, the fit (reflex._fit), against the reference on the 132 cycles of
 * build/data/h6_reflex.bin recorded in full (tools/record_inputs.py reflex). On the reference's own
 * samples Z and targets Y, fs_foresee_fit must give:
 *
 *   - the standardisation (the features' means and deviations), the envelope (lo, hi) and the output
 *     range (ylo, yhi) within 1e-9 x max(1, |reference|);
 *   - the weights within 1e-8, relative: for each output, the largest difference at most 1e-8 of the
 *     largest weight of that output. The reference solves the normal equations with OpenBLAS and LAPACK;
 *     the port sums them in fixed blocks and eliminates with partial pivoting (PLAN.md 6.5);
 *   - the same bits with one worker thread and with four (PLAN.md decision 13).
 *
 *   test_fit [build/data/h6_reflex.bin]
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "foresee.h"
#include "reflex.h"
#include "reflex_data.h"
#include "test.h"

#define TOL 1e-9
#define TOL_W 1e-8

static long bad_values;

static void close_all(struct rx_cmp *c, const char *what, const double *got, const double *ref, int n,
                      const struct rx_rec *r)
{
    for (int i = 0; i < n; i++) {
        if (!rx_close(c, got[i], ref[i], TOL) && bad_values++ < 20)
            fprintf(stderr, "run %ld cycle %ld: %s[%d] = %.17g, reference %.17g\n", r->run, r->cyc, what, i, got[i],
                    ref[i]);
    }
}

static int same_fit(const struct fs_reflex *a, const struct fs_reflex *b)
{
    return a->has_model == b->has_model && memcmp(a->W, b->W, sizeof a->W) == 0 &&
           memcmp(a->mu_z, b->mu_z, sizeof a->mu_z) == 0 && memcmp(a->sd, b->sd, sizeof a->sd) == 0 &&
           memcmp(a->lo, b->lo, sizeof a->lo) == 0 && memcmp(a->hi, b->hi, sizeof a->hi) == 0 &&
           memcmp(a->ylo, b->ylo, sizeof a->ylo) == 0 && memcmp(a->yhi, b->yhi, sizeof a->yhi) == 0;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build/data/h6_reflex.bin";
    static struct fs_reflex R1, R4;
    size_t len, off = 0;
    unsigned char *buf = rx_load(path, &len);
    struct rx_rec r;
    struct rx_cmp cs = {0, 0, 0.0};
    long nfit = 0, w_same = 0, w_n = 0, threads_same = 0;
    double w_worst = 0.0;
    int rc;

    if (!buf) {
        perror(path);
        return 2;
    }
    struct fs_foresee *F1 = fs_foresee_new(1), *F4 = fs_foresee_new(4);
    if (!F1 || !F4) {
        fprintf(stderr, "fs_foresee_new failed\n");
        return 2;
    }
    while ((rc = rx_next(buf, len, &off, &r)) == 1) {
        if (!r.has_zy) continue;
        nfit++;
        snprintf(t_context, sizeof t_context, "run %ld cycle %ld (t_obs %.3f): %d samples", r.run, r.cyc, r.t_obs,
                 r.nzy);
        T_CHECK(r.has_model && r.nzy >= 30);
        if (!r.has_model) continue;
        memset(&R1, 0, sizeof R1);
        memset(&R4, 0, sizeof R4);
        const double (*Z)[FS_NF] = (const double (*)[FS_NF])r.Z;
        const double (*Y)[2] = (const double (*)[2])r.Y;
        T_CHECK(fs_foresee_fit(F1, Z, Y, r.nzy, &R1) == 0);
        T_CHECK(fs_foresee_fit(F4, Z, Y, r.nzy, &R4) == 0);
        T_CHECK(R1.has_model == 1);
        int same = same_fit(&R1, &R4);
        T_CHECK(same);
        threads_same += same;
        long b0 = bad_values;
        close_all(&cs, "mu", R1.mu_z, r.mu_z, FS_NF, &r);
        close_all(&cs, "sd", R1.sd, r.sd, FS_NF, &r);
        close_all(&cs, "lo", R1.lo, r.lo, FS_NF, &r);
        close_all(&cs, "hi", R1.hi, r.hi, FS_NF, &r);
        close_all(&cs, "ylo", R1.ylo, r.ylo, 2, &r);
        close_all(&cs, "yhi", R1.yhi, r.yhi, 2, &r);
        for (int c = 0; c < 2; c++) {
            double big = 0.0, d = 0.0;
            for (int i = 0; i < FS_RX_NW; i++) {
                big = fmax(big, fabs(r.W[i * 2 + c]));
                d = fmax(d, fabs(R1.W[i][c] - r.W[i * 2 + c]));
                w_n++;
                w_same += R1.W[i][c] == r.W[i * 2 + c];
            }
            if (!(d <= TOL_W * big) && bad_values++ < 20)
                fprintf(stderr, "run %ld cycle %ld: output %d, largest weight difference %.3g, largest weight %.3g\n",
                        r.run, r.cyc, c, d, big);
            if (big > 0.0) w_worst = fmax(w_worst, d / big);
        }
        T_CHECK(bad_values == b0);
    }
    t_context[0] = '\0';
    T_CHECK(rc == 0);
    T_CHECK(nfit >= 50);
    printf("H8: %ld fits; standardisation, envelope and output range: %ld values, %ld identical bit for bit, "
           "largest difference %.3g; weights: %ld, %ld identical, largest difference %.3g of the output's "
           "largest weight; the same bits with 1 and 4 threads in %ld\n",
           nfit, cs.n, cs.same, cs.worst, w_n, w_same, w_worst, threads_same);
    fs_foresee_free(F1);
    fs_foresee_free(F4);
    free(buf);
    return t_report("test_fit (H8)");
}
