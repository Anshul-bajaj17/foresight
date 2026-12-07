/*
 * The reflex (fs/reflex.py at dce0abc: Reflex, shift_index, lookup), shared by foresight's AI, which
 * fits it every 100 ms, and foresight's loop, which evaluates it every tick:
 *
 *   - the AI's predicted drive in rows of 10 ms (distance, heading turned since the observation, speed,
 *     heading relative to the lane);
 *   - the street's thresholds by distance and the oncoming car's by time, in 72 extended zones (60
 *     zones and 6 more each side, for the shift by the vehicle's heading offset);
 *   - the tracked object's predicted position in the sensor's frame;
 *   - the fit: the standardisation of the 9 features, the envelope and clip box, the output weights
 *     (64 hidden units of the fixed random layer FS_A_ELM, FS_B_ELM, which both sides hold as a
 *     constant, then the 9 standardised features and a constant), and the output range.
 *
 * The features, in this order (reflex.FEAT): x, ylo, yhi, rho, rho50, dylo, dyhi, dx, nz. The envelope
 * checks the first five (reflex.ENV_IDX).
 */
#ifndef FS_REFLEX_H
#define FS_REFLEX_H

#include "fs_const.h"

#define FS_RX_MAXN 120                      /* rows: 1.2 s in class kill (stall_slots), else 50 */
#define FS_RX_NW (FS_NH + FS_NF + 1)        /* the fit's features: 64 hidden, 9 linear, the constant */
#define FS_RX_NENV 5                        /* the envelope checks features 0 to 4 */

struct fs_reflex {
    double t_obs;                           /* the observation's time */
    double kappa, mu;                       /* the observation's road: curvature and friction */
    int n;                                  /* rows of the drive and of the tables */
    int has_o;                              /* the oncoming car's table (R.thr_o is not None) */
    int has_ov;                             /* the oncoming car's speed (R.ov is not None) */
    int has_known;                          /* the tracked object's prediction (R.known is not None) */
    int has_model;                          /* a fit (at least 30 samples) */
    int n_futures, n_samples;               /* the imagination's counts (R.n_futures, R.n_samples) */
    double ov;
    double s_plan[FS_RX_MAXN];
    double psi_plan[FS_RX_MAXN];
    double v_plan[FS_RX_MAXN];
    double epsi_plan[FS_RX_MAXN];
    double thr_s[FS_RX_MAXN][FS_ZE];
    double thr_o[FS_RX_MAXN][FS_ZE];
    double known[FS_RX_MAXN][2];
    double W[FS_RX_NW][2];
    double mu_z[FS_NF], sd[FS_NF], lo[FS_NF], hi[FS_NF];   /* R.mu (the features' means), R.sd, R.lo, R.hi */
    double ylo[2], yhi[2];
};

/* shift_index for one heading offset dpsi (rad, to the left of the predicted heading): for each of the
   60 zones the extended zones (lower, upper) it looks at */
void fs_shift_index(double dpsi, int lo[FS_ZN], int hi[FS_ZN]);

/* lookup for one vehicle (by_time False): per zone, the street's table tab_s at distance s (the row of
   s_plan at or before s) and, if tab_o is not NULL, the oncoming car's at row j_t, each the smaller of
   the two shifted extended zones; the smaller of the two tables. n is the tables' and s_plan's length. */
void fs_rx_lookup(const double (*tab_s)[FS_ZE], const double (*tab_o)[FS_ZE], const double *s_plan, int n,
                  double s, int j_t, double dpsi, double out[FS_ZN]);

/* Reflex.thr(s, tau, dpsi): the thresholds at distance s, time tau after the observation, heading
   offset dpsi */
void fs_rx_thr(const struct fs_reflex *R, double s, double tau, double dpsi, double thr[FS_ZN]);

/* Reflex.eval(z): the reflex's output (steering, acceleration) for the features z */
void fs_rx_eval(const struct fs_reflex *R, const double z[FS_NF], double d[2]);

/* Reflex.inside(z): are the features inside the envelope? */
int fs_rx_inside(const struct fs_reflex *R, const double z[FS_NF]);

/* Reflex.is_known(s, tau, x, ylo, yhi): is the hazard the object the AI tracks? */
int fs_rx_is_known(const struct fs_reflex *R, double s, double tau, double x, double ylo, double yhi);

#endif
