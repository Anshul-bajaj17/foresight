/*
 * H7 (PLAN.md 9.1): foresight's AI, its imagined futures, against the reference on the cycles recorded in
 * build/data/h6_reflex.bin (tools/record_inputs.py reflex). After fs_foresee_drive, fs_foresee_futures
 * must give, on every recorded cycle (528), the reference's counts of futures and of training samples;
 * and on the cycles recorded in full (every 4th: 132), every sample's features and targets within
 * 1e-9 x max(1, |reference|). The samples carry the loop's sensor noise from the reference's generator
 * (default_rng(int(t_obs * 1000) + 7)), so equal samples also mean the same draws in the same order.
 *
 * Reported, not checked: the fit (fs_foresee_fit) on the port's own samples against the reference's
 * weights, as the largest difference relative to the largest weight of the same output.
 *
 *   test_futures [build/data/h6_reflex.bin [build/data/h6_scenarios.txt [threads]]]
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

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build/data/h6_reflex.bin";
    const char *spath = argc > 2 ? argv[2] : "build/data/h6_scenarios.txt";
    int threads = argc > 3 ? atoi(argv[3]) : 4;
    static struct fs_scenario scn[RX_RUNS];
    static struct fs_reflex R;
    char err[256] = "";
    size_t len, off = 0;
    unsigned char *buf = rx_load(path, &len);
    struct rx_rec r;
    struct rx_cmp cz = {0, 0, 0.0}, cy = {0, 0, 0.0};
    long ncyc = 0, nfull = 0, counts_same = 0, bad_values = 0, nsamp = 0;
    double w_worst = 0.0;
    int rc;

    if (!buf) {
        perror(path);
        return 2;
    }
    if (rx_scenarios(spath, scn, err, sizeof err) != 0) {
        fprintf(stderr, "%s\n", err);
        return 2;
    }
    struct fs_foresee *F = fs_foresee_new(threads);
    if (!F) {
        fprintf(stderr, "fs_foresee_new failed\n");
        return 2;
    }
    while ((rc = rx_next(buf, len, &off, &r)) == 1) {
        struct fs_cycle_in in;
        ncyc++;
        snprintf(t_context, sizeof t_context, "run %ld cycle %ld (t_obs %.3f): futures %d samples %d", r.run, r.cyc,
                 r.t_obs, r.n_futures, r.n_samples);
        rx_cycle_in(&r, &scn[r.run], &in);
        memset(&R, 0, sizeof R);
        T_CHECK(fs_foresee_drive(F, &in, &R) == 0);
        T_CHECK(fs_foresee_futures(F, &in, &R) == 0);
        T_CHECK(R.n_futures == r.n_futures);
        T_CHECK(R.n_samples == r.n_samples && F->nsamp == r.n_samples);
        int same = R.n_futures == r.n_futures && R.n_samples == r.n_samples && F->nsamp == r.n_samples;
        counts_same += same;
        if (!r.has_zy) continue;
        nfull++;
        T_CHECK(r.nzy == r.n_samples);
        if (!same || r.nzy != r.n_samples) continue;
        nsamp += r.nzy;
        long b0 = bad_values;
        for (long i = 0; i < r.nzy; i++) {
            for (int k = 0; k < FS_NF; k++) {
                if (!rx_close(&cz, F->Z[i][k], r.Z[i * FS_NF + k], TOL) && bad_values++ < 20)
                    fprintf(stderr, "run %ld cycle %ld: Z[%ld][%d] = %.17g, reference %.17g\n", r.run, r.cyc, i, k,
                            F->Z[i][k], r.Z[i * FS_NF + k]);
            }
            for (int k = 0; k < 2; k++) {
                if (!rx_close(&cy, F->Y[i][k], r.Y[i * 2 + k], TOL) && bad_values++ < 20)
                    fprintf(stderr, "run %ld cycle %ld: Y[%ld][%d] = %.17g, reference %.17g\n", r.run, r.cyc, i, k,
                            F->Y[i][k], r.Y[i * 2 + k]);
            }
        }
        T_CHECK(bad_values == b0);
        /* reported only: the fit on the port's own samples */
        if (r.has_model && F->nsamp >= 30 && fs_foresee_fit(F, (const double (*)[FS_NF])F->Z,
                                                            (const double (*)[2])F->Y, F->nsamp, &R) == 0) {
            for (int c = 0; c < 2; c++) {
                double big = 0.0, d = 0.0;
                for (int i = 0; i < FS_RX_NW; i++) {
                    big = fmax(big, fabs(r.W[i * 2 + c]));
                    d = fmax(d, fabs(R.W[i][c] - r.W[i * 2 + c]));
                }
                if (big > 0.0) w_worst = fmax(w_worst, d / big);
            }
        }
    }
    t_context[0] = '\0';
    T_CHECK(rc == 0);
    T_CHECK(ncyc >= 200 && nfull >= 50);
    printf("H7: %ld cycles, the counts of futures and samples the same in %ld; %ld cycles in full, %ld samples: "
           "features %ld values (%ld identical bit for bit, largest difference %.3g), targets %ld values (%ld "
           "identical, largest %.3g), %ld beyond 1e-9 (relative to max(1, |reference|))\n",
           ncyc, counts_same, nfull, nsamp, cz.n, cz.same, cz.worst, cy.n, cy.same, cy.worst, bad_values);
    printf("H7, reported only: the fit on the port's own samples, largest weight difference %.3g of the output's "
           "largest weight\n", w_worst);
    fs_foresee_free(F);
    free(buf);
    return t_report("test_futures (H7)");
}
