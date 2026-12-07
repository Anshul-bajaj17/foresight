/*
 * The range zones' geometry, ported from fs/fast.py at dce0abc (sensor_pose, cast_boxes, cast_circles,
 * radial) for one pose at a time. The comments quote the reference.
 */
#include "zones.h"

#include <math.h>

#include "fs_math.h"

/* np.clip on doubles: MIN(MAX(x, lo), hi) with NumPy's clip macros */
static inline double np_clip(double v, double lo, double hi)
{
    double m = v > lo ? v : lo;
    return m < hi ? m : hi;
}

void fs_sensor_pose(double s, double ey, double epsi, double *sx, double *sy, double *ps)
{
    /* return s + FRONT * np.cos(epsi), ey + FRONT * np.sin(epsi), epsi */
    *sx = s + FS_FRONT * fs_cos(epsi);
    *sy = ey + FS_FRONT * fs_sin(epsi);
    *ps = epsi;
}

void fs_cast_boxes(double sx, double sy, double psi, const double (*boxes)[4], int nb, double rr[FS_ZN],
                   int which[FS_ZN])
{
    double dmin[2 * FS_ZN];
    int arg[2 * FS_ZN];

    if (nb == 0) {
        for (int z = 0; z < FS_ZN; z++) {
            rr[z] = FS_RMAX;
            which[z] = -1;
        }
        return;
    }
    for (int r = 0; r < 2 * FS_ZN; r++) {
        /* th = psi + RAYS; ix = 1.0 / np.cos(th); iy = 1.0 / np.sin(th) */
        double th = psi + FS_RAYS[r];
        double ix = 1.0 / fs_cos(th), iy = 1.0 / fs_sin(th);
        double best = INFINITY;
        int bi = 0;
        for (int b = 0; b < nb; b++) {
            double tx1 = (boxes[b][0] - sx) * ix;
            double tx2 = (boxes[b][1] - sx) * ix;
            double ty1 = (boxes[b][2] - sy) * iy;
            double ty2 = (boxes[b][3] - sy) * iy;
            /* tmin = np.maximum(np.minimum(tx1, tx2), np.minimum(ty1, ty2)); tmax likewise */
            double tmin = fs_nmax(fs_nmin(tx1, tx2), fs_nmin(ty1, ty2));
            double tmax = fs_nmin(fs_nmax(tx1, tx2), fs_nmax(ty1, ty2));
            double t0 = fs_nmax(tmin, 0.0);
            /* hit = tmax >= np.maximum(tmin, 0.0); d = np.where(hit, np.maximum(tmin, 0.0), np.inf) */
            double d = tmax >= t0 ? t0 : INFINITY;
            /* d.min(-1), d.argmin(-1): the first box with the least d (d is never NaN) */
            if (d < best) {
                best = d;
                bi = b;
            }
        }
        dmin[r] = best;
        arg[r] = bi;
    }
    for (int z = 0; z < FS_ZN; z++) {
        /* a, b2 = dmin[:, :ZN], dmin[:, ZN:]; rng = np.minimum(a, b2) */
        double a = dmin[z], b2 = dmin[FS_ZN + z];
        double rng = fs_nmin(a, b2);
        int w = a <= b2 ? arg[z] : arg[FS_ZN + z];
        /* np.isfinite(rng) & (rng < RMAX), without the C library: rng - rng is 0 only for a finite rng */
        which[z] = (rng - rng == 0.0 && rng < FS_RMAX) ? w : -1;
        rr[z] = fs_nmin(rng, FS_RMAX);
    }
}

void fs_cast_circles(double sx, double sy, double psi, const double *cx, const double *cy, const double *cr, int k,
                     double rng[FS_ZN], int idx[FS_ZN])
{
    for (int z = 0; z < FS_ZN; z++) {
        rng[z] = INFINITY;
        idx[z] = 0;
    }
    for (int i = 0; i < k; i++) {
        double dx = cx[i] - sx, dy = cy[i] - sy;
        double d = fs_hypot(dx, dy);
        /* beta = np.arctan2(dy, dx) - psi; alpha = np.arcsin(np.clip(cr / np.maximum(d, 1e-6), 0.0, 1.0)) */
        double beta = fs_atan2(dy, dx) - psi;
        double alpha = fs_asin(np_clip(cr[i] / fs_nmax(d, 1e-6), 0.0, 1.0));
        double hi = beta + alpha, lo = beta - alpha, val = d - cr[i];
        for (int z = 0; z < FS_ZN; z++) {
            /* cov = (Z_EDGES[:-1] < beta + alpha) & (Z_EDGES[1:] > beta - alpha) & (dx > 0) */
            int cov = FS_Z_EDGES[z] < hi && FS_Z_EDGES[z + 1] > lo && dx > 0;
            /* rng.min(1), rng.argmin(1): the first circle with the least range */
            if (cov && val < rng[z]) {
                rng[z] = val;
                idx[z] = i;
            }
        }
    }
}

void fs_zone_dirs(double psi, double c[FS_ZN], double s[FS_ZN])
{
    for (int z = 0; z < FS_ZN; z++) {
        double th = psi + FS_Z_CEN[z];
        c[z] = fs_cos(th);
        s[z] = fs_sin(th);
    }
}
