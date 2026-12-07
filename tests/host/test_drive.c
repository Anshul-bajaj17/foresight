/*
 * H6 (PLAN.md 9.1): foresight's AI, its predicted drive and the street's thresholds, against the
 * reference on every cycle recorded in build/data/h6_reflex.bin (528 cycles of eight closed-loop runs;
 * tools/record_inputs.py reflex). From each cycle's inputs (the observation, the vehicle's s, the IMU's
 * lateral acceleration, the commands already decided, the scenario's boxes) fs_foresee_drive must give:
 *
 *   - the observation with the side-slip estimate, and the predicted drive: states, observations and
 *     commands of every 10 ms row (nominal);
 *   - the plan: distance, heading turned, speed and heading error;
 *   - the street's thresholds and expected ranges, and the oncoming car's (72 extended zones);
 *   - the tracked object's prediction;
 *
 * each value within 1e-9 x max(1, |reference|), the same rows and the same presence of each part. At least
 * 200 cycles. The count of values identical bit for bit is printed.
 *
 *   test_drive [build/data/h6_reflex.bin [build/data/h6_scenarios.txt]]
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

static struct rx_cmp cmp;
static long bad_values;

static void close_all(const char *what, const double *got, const double *ref, size_t n, const struct rx_rec *r)
{
    for (size_t i = 0; i < n; i++) {
        if (!rx_close(&cmp, got[i], ref[i], TOL)) {
            if (bad_values++ < 20)
                fprintf(stderr, "run %ld cycle %ld: %s[%zu] = %.17g, reference %.17g\n", r->run, r->cyc, what, i,
                        got[i], ref[i]);
        }
    }
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build/data/h6_reflex.bin";
    const char *spath = argc > 2 ? argv[2] : "build/data/h6_scenarios.txt";
    static struct fs_scenario scn[RX_RUNS];
    static struct fs_reflex R;
    char err[256] = "";
    size_t len, off = 0;
    unsigned char *buf = rx_load(path, &len);
    struct rx_rec r;
    long ncyc = 0, runs[RX_RUNS] = {0};
    int rc;

    if (!buf) {
        perror(path);
        return 2;
    }
    if (rx_scenarios(spath, scn, err, sizeof err) != 0) {
        fprintf(stderr, "%s\n", err);
        return 2;
    }
    struct fs_foresee *F = fs_foresee_new(1);
    if (!F) {
        fprintf(stderr, "fs_foresee_new failed\n");
        return 2;
    }
    unsigned long f0;
    long b0;
    while ((rc = rx_next(buf, len, &off, &r)) == 1) {
        struct fs_cycle_in in;
        size_t n = (size_t)r.n;
        ncyc++;
        runs[r.run]++;
        snprintf(t_context, sizeof t_context, "run %ld cycle %ld (t_obs %.3f)", r.run, r.cyc, r.t_obs);
        rx_cycle_in(&r, &scn[r.run], &in);
        memset(&R, 0, sizeof R);
        f0 = t_failures;
        T_CHECK(fs_foresee_drive(F, &in, &R) == 0);
        T_CHECK(R.n == r.n && F->n == r.n);
        T_CHECK(R.has_o == r.has_o && R.has_ov == r.has_ov && R.has_known == r.has_known);
        if (t_failures != f0) continue;     /* the shapes differ: the values cannot be compared */
        T_CHECK(R.t_obs == r.t_obs && R.kappa == r.kappa && R.mu == r.mu);
        if (r.has_ov) T_CHECK(R.ov == r.ov);
        b0 = bad_values;
        close_all("o_used", F->o_used, r.o_used, NOBS, &r);
        close_all("nx", &F->nx[0][0], r.nx, n * NX, &r);
        close_all("no", &F->no[0][0], r.no, n * NOBS, &r);
        close_all("nu", &F->nu[0][0], r.nu, n * 2, &r);
        close_all("s_plan", R.s_plan, r.s_plan, n, &r);
        close_all("psi_plan", R.psi_plan, r.psi_plan, n, &r);
        close_all("v_plan", R.v_plan, r.v_plan, n, &r);
        close_all("epsi_plan", R.epsi_plan, r.epsi_plan, n, &r);
        close_all("thr_s", &R.thr_s[0][0], r.thr_s, n * FS_ZE, &r);
        close_all("rhat_s", &F->rhat_s[0][0], r.rhat_s, n * FS_ZE, &r);
        if (r.has_o) {
            close_all("thr_o", &R.thr_o[0][0], r.thr_o, n * FS_ZE, &r);
            close_all("rhat_o", &F->rhat_o[0][0], r.rhat_o, n * FS_ZE, &r);
        }
        if (r.has_known) close_all("known", &R.known[0][0], r.known, n * 2, &r);
        T_CHECK(bad_values == b0);
    }
    t_context[0] = '\0';
    T_CHECK(rc == 0);
    T_CHECK(ncyc >= 200);
    for (int i = 0; i < RX_RUNS; i++) T_CHECK(runs[i] > 0);
    printf("H6: %ld cycles of %d runs; %ld values, %ld identical to the reference bit for bit, %ld beyond 1e-9; "
           "largest difference %.3g (relative to max(1, |reference|))\n",
           ncyc, RX_RUNS, cmp.n, cmp.same, bad_values, cmp.worst);
    fs_foresee_free(F);
    free(buf);
    return t_report("test_drive (H6)");
}
