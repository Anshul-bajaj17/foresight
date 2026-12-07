/*
 * cluster and snap, ported from fs/reflex.py at dce0abc for one row of zones. The comments quote the
 * reference.
 */
#include "hazard.h"

#include <math.h>

#include "fs_num.h"

void fs_snap(const double zr[FS_ZN], const double zv[FS_ZN], double vw, const unsigned char dev[FS_ZN],
             struct fs_snap *s)
{
    double zd[FS_ZN], terms[FS_ZN];
    int has = 0, i0 = 0, lo, hi, go_l, go_r, cnt = 0;
    unsigned char ok[FS_ZN];

    /* has = dev.any(1); zd = np.where(dev, zr, np.inf); i0 = zd.argmin(1) (the first least); r0 = zd[i0] */
    for (int z = 0; z < FS_ZN; z++) {
        has |= dev[z];
        zd[z] = dev[z] ? zr[z] : INFINITY;
    }
    for (int z = 1; z < FS_ZN; z++)
        if (zd[z] < zd[i0]) i0 = z;
    double r0 = zd[i0];
    /* ok = dev & (np.abs(zr - r0) < CL_DR) */
    for (int z = 0; z < FS_ZN; z++) ok[z] = (unsigned char)(dev[z] && fs_abs(zr[z] - r0) < FS_CL_DR);
    /* grow to either side while the next zone is ok, at most CL_W zones */
    lo = hi = i0;
    go_l = go_r = has;
    for (int k = 1; k <= FS_CL_W; k++) {
        int il = i0 - k, ir = i0 + k;
        go_l = go_l && il >= 0 && ok[il];
        if (go_l) lo = il;
        go_r = go_r && ir < FS_ZN && ok[ir];
        if (go_r) hi = ir;
    }
    s->has = has;
    s->i0 = i0;
    s->lo = lo;
    s->hi = hi;
    s->nz = hi - lo + 1;
    s->r0 = r0;
    if (!has) {
        /* x * nan, ...: every feature is NaN */
        s->x = s->ylo = s->yhi = s->rho = s->fnz = NAN;
        return;
    }
    /* x = r0 * COS_C[i0]; ylo = r0 * SIN_E[lo]; yhi = r0 * SIN_E[np.minimum(hi + 1, ZN)] */
    s->x = r0 * FS_COS_C[i0];
    s->ylo = r0 * FS_SIN_E[lo];
    s->yhi = r0 * FS_SIN_E[hi + 1 < FS_ZN ? hi + 1 : FS_ZN];
    /* rho_z = zv + vw * COS_C; m = lo <= idx <= hi; rho = (rho_z * m).sum(1) / np.maximum(m.sum(1), 1),
       a pairwise sum over all 60 zones (the zones outside m add zeros) */
    for (int z = 0; z < FS_ZN; z++) {
        int m = z >= lo && z <= hi;
        terms[z] = (zv[z] + vw * FS_COS_C[z]) * (m ? 1.0 : 0.0);
        cnt += m;
    }
    s->rho = np_sum(terms, FS_ZN, 1) / (double)(cnt > 1 ? cnt : 1);
    s->fnz = (double)s->nz;
}
