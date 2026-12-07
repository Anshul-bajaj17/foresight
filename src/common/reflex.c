/*
 * The reflex's tables and its evaluation, ported from fs/reflex.py at dce0abc (shift_index, lookup,
 * Reflex.eval, Reflex.inside, Reflex.is_known, Reflex.thr) for one vehicle at a time. The comments quote
 * the reference.
 */
#include "reflex.h"

#include "fs_math.h"
#include "fs_num.h"

/* np.floor(pos).astype(int) or np.ceil(...), then np.clip(..., 0, ZE - 1); NaN gives 0 as NumPy's cast does
   (the most negative integer), without converting an out-of-range double */
static int zone_index(double v)
{
    if (!(v > 0.0)) return 0;
    if (v > (double)(FS_ZE - 1)) return FS_ZE - 1;
    return (int)v;
}

/* an index from int(round(x)) (Python's round: half to even), kept within +-1e6 */
static int round_index(double x)
{
    double r = fs_round_even(x);
    if (!(r > -1e6)) return -1000000;
    if (r > 1e6) return 1000000;
    return (int)r;
}

void fs_shift_index(double dpsi, int lo[FS_ZN], int hi[FS_ZN])
{
    for (int z = 0; z < FS_ZN; z++) {
        /* pos = np.round((Z_CEN + dpsi - ZE_CEN[0]) / DZ, 6) */
        double pos = np_round6(((FS_Z_CEN[z] + dpsi) - FS_ZE_CEN[0]) / FS_DZ);
        lo[z] = zone_index(fs_floor_z(pos));
        hi[z] = zone_index(fs_ceil_z(pos));
    }
}

void fs_rx_lookup(const double (*tab_s)[FS_ZE], const double (*tab_o)[FS_ZE], const double *s_plan, int n,
                  double s, int j_t, double dpsi, double out[FS_ZN])
{
    int lo[FS_ZN], hi[FS_ZN], a = 0, b = n, js, jt;
    fs_shift_index(dpsi, lo, hi);
    /* js = np.clip(np.searchsorted(s_plan, s, 'right') - 1, 0, len(s_plan) - 1): the first row after s,
       less one (s_plan never decreases; a NaN s sorts last) */
    while (a < b) {
        int m = a + (b - a) / 2;
        if (s < s_plan[m]) b = m;
        else a = m + 1;
    }
    js = a - 1;
    if (js < 0) js = 0;
    if (js > n - 1) js = n - 1;
    for (int z = 0; z < FS_ZN; z++) out[z] = fs_nmin(tab_s[js][lo[z]], tab_s[js][hi[z]]);
    if (!tab_o) return;
    /* jt = np.clip(j_t, 0, len(tab_o) - 1); ro = ...; np.minimum(rs, ro) */
    jt = j_t < 0 ? 0 : j_t > n - 1 ? n - 1 : j_t;
    for (int z = 0; z < FS_ZN; z++) out[z] = fs_nmin(out[z], fs_nmin(tab_o[jt][lo[z]], tab_o[jt][hi[z]]));
}

void fs_rx_thr(const struct fs_reflex *R, double s, double tau, double dpsi, double thr[FS_ZN])
{
    /* j_t = int(round(tau / STEP)) */
    fs_rx_lookup((const double (*)[FS_ZE])R->thr_s, R->has_o ? (const double (*)[FS_ZE])R->thr_o : 0, R->s_plan,
                 R->n, s, round_index(tau / FS_STEP), dpsi, thr);
}

void fs_rx_eval(const struct fs_reflex *R, const double z[FS_NF], double d[2])
{
    double zs[FS_NF], h[FS_NH];
    /* zs = np.clip((z - self.mu) / self.sd, self.lo, self.hi) */
    for (int k = 0; k < FS_NF; k++) zs[k] = np_clip((z[k] - R->mu_z[k]) / R->sd[k], R->lo[k], R->hi[k]);
    /* h = np.tanh(zs @ A_ELM + B_ELM): each dot product first to last, then the bias (all outputs together,
       input by input: the same steps for each) */
    double a[FS_NH];
    for (int j = 0; j < FS_NH; j++) a[j] = 0.0;
    for (int k = 0; k < FS_NF; k++)
        for (int j = 0; j < FS_NH; j++) a[j] += zs[k] * FS_A_ELM[k][j];
    for (int j = 0; j < FS_NH; j++) a[j] = a[j] + FS_B_ELM[j];
    fs_tanh_n(a, h, FS_NH);
    /* np.clip(np.concatenate([h, zs, [1.0]]) @ self.W, self.ylo, self.yhi) */
    for (int c = 0; c < 2; c++) {
        double acc = 0.0;
        for (int j = 0; j < FS_NH; j++) acc += h[j] * R->W[j][c];
        for (int k = 0; k < FS_NF; k++) acc += zs[k] * R->W[FS_NH + k][c];
        acc += 1.0 * R->W[FS_RX_NW - 1][c];
        d[c] = np_clip(acc, R->ylo[c], R->yhi[c]);
    }
}

int fs_rx_inside(const struct fs_reflex *R, const double z[FS_NF])
{
    /* zs = ((z - self.mu) / self.sd)[ENV_IDX]; np.all(zs >= self.lo[ENV_IDX]) and np.all(zs <= self.hi[ENV_IDX]) */
    for (int k = 0; k < FS_RX_NENV; k++) {
        double zs = (z[k] - R->mu_z[k]) / R->sd[k];
        if (!(zs >= R->lo[k]) || !(zs <= R->hi[k])) return 0;
    }
    return 1;
}

int fs_rx_is_known(const struct fs_reflex *R, double s, double tau, double x, double ylo, double yhi)
{
    if (!R->has_known) return 0;
    /* j = min(int(round(tau / STEP)), len(self.known) - 1) (a negative index counts from the end) */
    int j = round_index(tau / FS_STEP);
    if (j > R->n - 1) j = R->n - 1;
    if (j < 0) j += R->n;
    if (j < 0) j = 0;
    /* xe = self.known[j, 0] + (self.s_plan[j] - s); ye = self.known[j, 1] */
    double xe = R->known[j][0] + (R->s_plan[j] - s), ye = R->known[j][1];
    /* abs(x - xe) < KNOWN_GX + 0.1 * abs(xe) and ylo - KNOWN_GY <= ye <= yhi + KNOWN_GY */
    return fs_abs(x - xe) < FS_KNOWN_GX + 0.1 * fs_abs(xe) && ylo - FS_KNOWN_GY <= ye && ye <= yhi + FS_KNOWN_GY;
}
