/*
 * NumPy's and Python's arithmetic where the reference relies on it (PLAN.md 6.5), without the C library:
 *
 *   py_max, py_min      Python's built-in max and min of two floats: the first unless the second is
 *                       strictly greater (smaller)
 *   fs_nmax, fs_nmin    np.maximum and np.minimum (zones.h): NaN-propagating
 *   np_clip             np.clip: MIN(MAX(x, lo), hi) with NumPy's clip macros
 *   np_sum              np.sum of a contiguous vector: 0.0 plus NumPy's pairwise sum (8 accumulators up
 *                       to 128 elements, halves above)
 *   np_arange           np.arange(start, stop, step) for doubles: its length and its fill, which takes the
 *                       step again from the first two values
 *   np_round6           np.round(x, 6): rint(x * 1e6) / 1e6
 *   fs_ceil             ceil for the shift index, from musl's floor
 *   fs_abs, fs_sqrt     the processor's exact operations (np.abs, np.sqrt), not the C library's
 *   fs_floor_z, fs_ceil_z  floor and ceil, exact but for the sign of a zero (for indices only)
 *
 * np_clip, np_sum, np_pairwise and np_arange port NumPy 2.5.5's C code (its clip macros, DOUBLE_pairwise_sum in
 * loops_utils.h.src, arange's fill), under NumPy's BSD licence: src/rng/numpy/LICENSE-numpy.txt (README.md,
 * third-party code).
 */
#ifndef FS_NUM_H
#define FS_NUM_H

#include <stddef.h>

#include "fs_math.h"
#include "fs_sched.h"
#include "zones.h"

static inline double py_max(double a, double b)
{
    return b > a ? b : a;
}

static inline double py_min(double a, double b)
{
    return b < a ? b : a;
}

static inline double np_clip(double v, double lo, double hi)
{
    double m = (v > lo || v != v) ? v : lo;
    return (m < hi || m != m) ? m : hi;
}

/* NumPy's DOUBLE_pairwise_sum (loops_utils.h.src) over n elements with a stride (in elements) */
static inline double np_pairwise(const double *a, size_t n, size_t stride)
{
    if (n < 8) {
        double res = -0.0;
        for (size_t i = 0; i < n; i++) res += a[i * stride];
        return res;
    }
    if (n <= 128) {
        double r[8], res;
        size_t i;
        for (int k = 0; k < 8; k++) r[k] = a[(size_t)k * stride];
        for (i = 8; i < n - (n % 8); i += 8)
            for (int k = 0; k < 8; k++) r[k] += a[(i + (size_t)k) * stride];
        res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; i++) res += a[i * stride];
        return res;
    }
    size_t n2 = n / 2;
    n2 -= n2 % 8;
    return np_pairwise(a, n2, stride) + np_pairwise(a + n2 * stride, n - n2, stride);
}

/* np.sum / np.add.reduce of a vector: the identity 0.0, plus the pairwise sum */
static inline double np_sum(const double *a, size_t n, size_t stride)
{
    return 0.0 + np_pairwise(a, n, stride);
}

/* np.arange(start, stop, step) for doubles: writes at most cap values; returns the length NumPy gives */
static inline int np_arange(double start, double stop, double step, double *out, int cap)
{
    double len_f = (stop - start) / step;
    double c = -fs_floor(-len_f);                 /* ceil */
    int n = c > 0 ? (int)c : 0;
    if (n > cap) return -1;
    if (n > 0) out[0] = start;
    if (n > 1) out[1] = start + step;
    double delta = n > 1 ? out[1] - start : 0.0;  /* DOUBLE_fill: the step again from the first two */
    for (int i = 2; i < n; i++) out[i] = start + (double)i * delta;
    return n;
}

static inline double np_round6(double x)
{
    return fs_round_even(x * 1000000.0) / 1000000.0;
}

static inline double fs_ceil(double x)
{
    return -fs_floor(-x);
}

/* floor and ceil without a call: exact for |x| < 4e18 (else musl's); a zero result may lose its sign, so
   these are for indices only (reflex.shift_index) */
static inline double fs_floor_z(double x)
{
    if (!(x > -4e18 && x < 4e18)) return fs_floor(x);
    double t = (double)(long long)x;
    return t > x ? t - 1.0 : t;
}

static inline double fs_ceil_z(double x)
{
    if (!(x > -4e18 && x < 4e18)) return -fs_floor(-x);
    double t = (double)(long long)x;
    return t < x ? t + 1.0 : t;
}

static inline double fs_abs(double x)
{
    return __builtin_fabs(x);
}

static inline double fs_sqrt(double x)
{
    return __builtin_sqrt(x);
}

#endif
