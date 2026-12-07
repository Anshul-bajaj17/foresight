/*
 * The hazard of one row of zones (fs/reflex.py at dce0abc: cluster, snap), shared by foresight's AI (its
 * imagined futures) and its loop (every tick): the nearest deviating zone and its deviating neighbours
 * within CL_DR of its range (at most CL_W either side), and the hazard's instantaneous features.
 */
#ifndef FS_HAZARD_H
#define FS_HAZARD_H

#include "fs_const.h"

struct fs_snap {
    int has;                /* any zone deviates */
    int i0, lo, hi, nz;     /* cluster: the nearest zone, the outer zones, their count (hi - lo + 1) */
    double r0;              /* the nearest zone's range (inf if none) */
    double x, ylo, yhi;     /* snap: distance ahead, lateral positions of the outer zone edges */
    double rho;             /* the mean of the zones' own radial speed (zv + vw cos) */
    double fnz;             /* nz as a double; x to fnz are NaN when has is 0 */
};

/* cluster(zr, dev) and snap(zr, zv, vw, dev) for one row; dev[z] is 0 or 1 */
void fs_snap(const double zr[FS_ZN], const double zv[FS_ZN], double vw, const unsigned char dev[FS_ZN],
             struct fs_snap *s);

#endif
