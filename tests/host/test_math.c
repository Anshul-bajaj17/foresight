/*
 * H2 (PLAN.md 9.1): the port's math functions other than tanh within one ulp of the host's glibc, on a
 * million inputs each, from the ranges the port uses and wider ones. floor and scalbn must be equal.
 * Prints, per function, how many results differ by one ulp and, as information only (not checked), how
 * many differ from glibc's in any bit. The reference calls these functions through NumPy or Python's math
 * module, which give glibc's results for sin, cos, tan, exp, arcsin and arctan2 (decision 17's check of
 * the reference's environment); log1p, atan and scalbn it does not call itself. tanh is not in H2: the
 * reference's tanh is NumPy's own, not glibc's, and H2t checks the port's against it bit for bit (the
 * user's decision on question 9, decision 21).
 *
 * H2t: fs_tanh (and its vector form fs_tanh_n) identical, bit for bit, to NumPy 2.5.5's np.tanh (the reference's tanh, which is not
 * glibc's) on the million inputs of tests/data/h2_tanh.txt (tools/record_inputs.py tanh), drawn here
 * again with the port of NumPy's generator (H1).
 *
 * Linked with the host's libm, which provides the functions without the fs_ prefix.
 *
 *   test_math [tests/data/h2_tanh.txt]
 */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs_math.h"
#include "fs_rng.h"
#include "sha256.h"
#include "test.h"

#define N 1000000

static uint64_t rs = 0x2545F4914F6CDD1Du;

static uint64_t next(void)
{
    rs ^= rs >> 12;
    rs ^= rs << 25;
    rs ^= rs >> 27;
    return rs * 2685821657736338717u;
}

static double unif(double a, double b)        /* uniform in [a, b) */
{
    return a + (b - a) * ((double)(next() >> 11) * 0x1p-53);
}

static double logu(double lo, double hi)      /* log-uniform magnitude in [lo, hi), random sign */
{
    double m = exp(unif(log(lo), log(hi)));
    return (next() & 1) ? -m : m;
}

static int64_t ordered(double a)
{
    int64_t i;
    memcpy(&i, &a, 8);
    return i < 0 ? INT64_MIN - i : i;
}

/* 0 if equal (NaN with NaN), else the distance in ulps (capped), or a large value for a NaN mismatch */
static uint64_t dist(double a, double b)
{
    if (isnan(a) || isnan(b)) return isnan(a) && isnan(b) ? 0 : UINT64_MAX;
    int64_t ia = ordered(a), ib = ordered(b);
    return ia > ib ? (uint64_t)ia - (uint64_t)ib : (uint64_t)ib - (uint64_t)ia;
}

struct tally {
    const char *name;
    long n, one, over, bits;
    double worst_x, worst_y;
};

static void see(struct tally *t, double ours, double ref, double x, double y, uint64_t allowed)
{
    uint64_t d = dist(ours, ref);
    t->n++;
    if (d == 1) t->one++;
    if (d != 0) t->bits++;
    if (d > allowed) {
        if (t->over++ == 0) { t->worst_x = x; t->worst_y = y; }
    }
}

static void done(struct tally *t)
{
    snprintf(t_context, sizeof t_context, "%s: first input beyond the bound: %a, %a", t->name, t->worst_x, t->worst_y);
    T_CHECK(t->over == 0);
    printf("  %-6s %7ld inputs: %6ld one ulp apart, %ld beyond the bound; %ld differ from glibc's in any bit "
           "(information only)\n", t->name, t->n, t->one, t->over, t->bits);
}

typedef double (*f1)(double);

static void one_arg(const char *name, f1 ours, f1 ref, const double *lo, const double *hi, int nranges, int logscale)
{
    struct tally t = { name, 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i < N; i++) {
        int k = i % nranges;
        double x = logscale && k == nranges - 1 ? logu(lo[k], hi[k]) : unif(lo[k], hi[k]);
        see(&t, ours(x), ref(x), x, 0, 1);
    }
    done(&t);
}

/* H2t: returns the number of sets checked */
static int h2t(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[256];
    uint64_t seed = 0;
    long n = 0;
    int sets = 0, pairs = 0;
    struct fs_rng r;
    double *x, *y;

    if (!f) { perror(path); exit(2); }
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        if (sscanf(line, "seed %" SCNu64, &seed) == 1) { fs_rng_seed(&r, seed); continue; }
        if (sscanf(line, "n %ld", &n) == 1) break;
    }
    x = malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
    y = malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
    if (!x || !y || n <= 0) { fprintf(stderr, "bad %s\n", path); exit(2); }
    while (fgets(line, sizeof line, f)) {
        char want[65], hex[65], lo_s[64], hi_s[64];
        uint64_t px, py;
        struct fs_sha256 s;
        if (line[0] == '#') continue;
        if (sscanf(line, "range %63s %63s %64s", lo_s, hi_s, want) == 3) {
            double lo = strtod(lo_s, NULL), hi = strtod(hi_s, NULL);
            for (long i = 0; i < n; i++) x[i] = lo + (hi - lo) * fs_rng_double(&r);
        } else if (sscanf(line, "bits %64s", want) == 1) {
            for (long i = 0; i < n; i++) {
                uint64_t u = fs_rng_next64(&r);
                memcpy(&x[i], &u, 8);
            }
        } else if (sscanf(line, "pair %" SCNx64 " %" SCNx64, &px, &py) == 2) {
            uint64_t ux, uy;
            memcpy(&ux, &x[pairs], 8);
            memcpy(&uy, &y[pairs], 8);
            snprintf(t_context, sizeof t_context, "H2t set %d, input %d: %016" PRIx64, sets, pairs, px);
            T_CHECK(ux == px && uy == py);
            pairs++;
            continue;
        } else {
            fprintf(stderr, "bad line: %s", line);
            exit(2);
        }
        sets++;
        pairs = 0;
        fs_sha256_init(&s);
        for (long i = 0; i < n; i++) {
            unsigned char b[8];
            uint64_t u;
            y[i] = fs_tanh(x[i]);
            memcpy(&u, &y[i], 8);
            for (int k = 0; k < 8; k++) b[k] = (unsigned char)(u >> (8 * k));
            fs_sha256_update(&s, b, 8);
        }
        fs_sha256_hex(&s, hex);
        snprintf(t_context, sizeof t_context, "H2t set %d", sets);
        T_CHECK(strcmp(hex, want) == 0);
        /* the vector form (fs_tanh_n: the network, the fit) gives the scalar's bits, whole and at odd ends */
        long vdiff = 0;
        double *yv = malloc(sizeof(double) * (size_t)n);
        if (!yv) exit(2);
        fs_tanh_n(x, yv, (int)n);
        for (long i = 0; i < n; i++) vdiff += memcmp(&yv[i], &y[i], 8) != 0;
        for (int len = 1; len <= 9 && len + 3 <= n; len++) {
            fs_tanh_n(x + 3, yv, len);
            for (int i = 0; i < len; i++) vdiff += memcmp(&yv[i], &y[3 + i], 8) != 0;
        }
        free(yv);
        T_CHECK(vdiff == 0);
        printf("  H2t set %d: %ld inputs, np.tanh's bits %s; the vector form %s\n", sets, n,
               strcmp(hex, want) == 0 ? "reproduced" : "NOT reproduced", vdiff == 0 ? "the same" : "DIFFERS");
    }
    fclose(f);
    free(x);
    free(y);
    return sets;
}

int main(int argc, char **argv)
{
    printf("H2t: fs_tanh against NumPy's np.tanh\n");
    {
        int sets = h2t(argc > 1 ? argv[1] : "tests/data/h2_tanh.txt");
        snprintf(t_context, sizeof t_context, "H2t: five sets");
        T_CHECK(sets == 5);
    }
    printf("H2: the port's math functions against the host's glibc, %d inputs each (tanh: H2t)\n", N);
    {
        const double lo[] = { -745, -20, 1e-12 }, hi[] = { 709.7, 20, 700 };
        one_arg("exp", fs_exp, exp, lo, hi, 3, 1);
    }
    {
        const double lo[] = { -1, -0.5, 1e-15 }, hi[] = { 1, 0.5, 1e10 };
        struct tally t = { "log1p", 0, 0, 0, 0, 0, 0 };
        for (int i = 0; i < N; i++) {
            int k = i % 3;
            double x = k == 2 ? fabs(logu(lo[k], hi[k])) : unif(lo[k], hi[k]);
            if (x <= -1.0) x = -0.999999;
            see(&t, fs_log1p(x), log1p(x), x, 0, 1);
        }
        done(&t);
    }
    {
        const double lo[] = { -10, -1e6, 1e-10 }, hi[] = { 10, 1e6, 1e300 };
        one_arg("sin", fs_sin, sin, lo, hi, 3, 1);
        one_arg("cos", fs_cos, cos, lo, hi, 3, 1);
        one_arg("tan", fs_tan, tan, lo, hi, 3, 1);
    }
    {
        const double lo[] = { -10, -1e6, 1e-10 }, hi[] = { 10, 1e6, 1e300 };
        one_arg("atan", fs_atan, atan, lo, hi, 3, 1);
    }
    {
        const double lo[] = { -1, -0.01, 1e-12 }, hi[] = { 1, 0.01, 1 };
        one_arg("asin", fs_asin, asin, lo, hi, 3, 1);
    }
    {
        struct tally t = { "atan2", 0, 0, 0, 0, 0, 0 };
        for (int i = 0; i < N; i++) {
            double y, x;
            switch (i % 4) {
            case 0: y = unif(-50, 50); x = unif(-50, 50); break;
            case 1: y = unif(-5, 5); x = unif(0.5, 40); break;           /* the zones' bearings */
            case 2: y = logu(1e-10, 1e10); x = logu(1e-10, 1e10); break;
            default: y = unif(-1, 1); x = (i & 8) ? 0.0 : -0.0; break;
            }
            see(&t, fs_atan2(y, x), atan2(y, x), y, x, 1);
        }
        done(&t);
    }
    {
        struct tally t = { "hypot", 0, 0, 0, 0, 0, 0 };
        for (int i = 0; i < N; i++) {
            double x, y;
            if (i % 2) { x = unif(-50, 50); y = unif(-50, 50); }
            else { x = logu(1e-300, 1e300); y = logu(1e-300, 1e300); }
            see(&t, fs_hypot(x, y), hypot(x, y), x, y, 1);
        }
        done(&t);
    }
    {
        struct tally t = { "floor", 0, 0, 0, 0, 0, 0 };
        for (int i = 0; i < N; i++) {
            double x = (i % 2) ? unif(-1e3, 1e3) : logu(1e-5, 1e18);
            see(&t, fs_floor(x), floor(x), x, 0, 0);
        }
        done(&t);
    }
    {
        struct tally t = { "scalbn", 0, 0, 0, 0, 0, 0 };
        for (int i = 0; i < N; i++) {
            double x = logu(1e-300, 1e300);
            int n = (int)(next() % 4200) - 2100;
            see(&t, fs_scalbn(x, n), scalbn(x, n), x, n, 0);
        }
        done(&t);
    }
    return t_report("test_math (H2)");
}
