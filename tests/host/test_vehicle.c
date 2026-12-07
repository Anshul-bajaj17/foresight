/*
 * H3 (PLAN.md 9.1): the vehicle model against the reference on the 10,000 recorded rows of
 * build/data/h3_vehicle.bin (tools/record_inputs.py model): the world's steps, the AI's predicted drive
 * and its futures. Derivatives, the lateral acceleration and the step's result within 1e-12 relative
 * (with 1e-15 absolute as the floor, for values within 1e-3 of zero).
 *
 * Row: x[8] u[2] mu_f mu_r kappa Fg Mg vfloor dt p[15] | deriv dx[8] ay | step x[8]   (49 doubles)
 *
 *   test_vehicle [build/data/h3_vehicle.bin]
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "vehicle.h"

#define COLS 49

static int close_rel(double ours, double ref)
{
    double tol = 1e-12 * fmax(fabs(ref), 1e-3);
    return fabs(ours - ref) <= tol;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build/data/h3_vehicle.bin";
    FILE *f = fopen(path, "rb");
    double row[COLS], worst = 0.0;
    long n = 0, exact = 0;

    if (!f) { perror(path); return 2; }
    while (fread(row, sizeof(double), COLS, f) == COLS) {
        const double *x = row, *u = row + 8, *e = row + 10, *pv = row + 17, *dx_ref = row + 32, *xn_ref = row + 41;
        double ay_ref = row[40], dx[NX], ay, xs[NX], ay2;
        struct fs_params p;
        int same = 1;
        memcpy(&p, pv, sizeof p);
        n++;
        snprintf(t_context, sizeof t_context, "row %ld (dt %g, vx %g)", n - 1, e[6], x[X_VX]);
        fs_deriv(x, u, e[0], e[1], e[2], e[3], e[4], &p, e[5], dx, &ay);
        for (int i = 0; i < NX; i++) {
            T_CHECK(close_rel(dx[i], dx_ref[i]));
            same &= dx[i] == dx_ref[i];
            if (dx_ref[i] != 0.0) worst = fmax(worst, fabs(dx[i] - dx_ref[i]) / fabs(dx_ref[i]));
        }
        T_CHECK(close_rel(ay, ay_ref));
        memcpy(xs, x, sizeof xs);
        fs_step(xs, u, e[6], e[0], e[1], e[2], e[3], e[4], &p, e[5], &ay2);
        for (int i = 0; i < NX; i++) {
            T_CHECK(close_rel(xs[i], xn_ref[i]));
            same &= xs[i] == xn_ref[i];
        }
        exact += same && ay == ay_ref;
    }
    fclose(f);
    t_context[0] = '\0';
    T_CHECK(n == 10000);
    printf("H3: %ld rows; %ld identical to the reference bit for bit; largest relative difference of a derivative %.3g\n",
           n, exact, worst);
    return t_report("test_vehicle (H3)");
}
