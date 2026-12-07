/*
 * The range zones' geometry (fs/fast.py at dce0abc), shared by the simulator (what the sensor returns)
 * and the AI (src/ai/foresee.c: what it expects the sensor to return): 60 zones of 1 degree from -30 to +30
 * degrees, sensor at the front bumper, two rays per zone for boxes, maximum range RMAX.
 *
 * The reference computes these for arrays of poses; here one pose at a time, with the same expressions
 * in the same order. NumPy's minimum and maximum propagate NaN; so do fs_nmin and fs_nmax.
 */
#ifndef FS_ZONES_H
#define FS_ZONES_H

#include "fs_const.h"

/* NumPy's np.minimum and np.maximum on doubles (loops_minmax: NaN-propagating) */
static inline double fs_nmin(double a, double b)
{
    return (a <= b || a != a) ? a : b;
}

static inline double fs_nmax(double a, double b)
{
    return (a >= b || a != a) ? a : b;
}

/* sensor_pose: the front-bumper sensor's position and heading in road coordinates (straight road) */
void fs_sensor_pose(double s, double ey, double epsi, double *sx, double *sy, double *ps);

/* cast_boxes for one pose: the range to axis-aligned boxes (x0 x1 y0 y1) per zone (RMAX if nothing)
   and the index of the box hit (-1 if none) */
void fs_cast_boxes(double sx, double sy, double psi, const double (*boxes)[4], int nb, double rr[FS_ZN],
                   int which[FS_ZN]);

/* cast_circles for one pose and k circles: the range per zone (INFINITY if none) and the index of the
   circle (argmin: 0 if none) */
void fs_cast_circles(double sx, double sy, double psi, const double *cx, const double *cy, const double *cr, int k,
                     double rng[FS_ZN], int idx[FS_ZN]);

/* cos and sin of psi + Z_CEN[z], the zones' centre directions, for fs_radial */
void fs_zone_dirs(double psi, double c[FS_ZN], double s[FS_ZN]);

/* radial: the radial velocity seen in a zone of a return moving at (ox, oy) from an ego moving at
   (vx, vy), road coordinates: (ox - vx) cos(th) + (oy - vy) sin(th), th = psi + Z_CEN[z] */
static inline double fs_radial(double c, double s, double vx, double vy, double ox, double oy)
{
    return (ox - vx) * c + (oy - vy) * s;
}

#endif
