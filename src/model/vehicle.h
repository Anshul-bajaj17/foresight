/*
 * The vehicle model (fs/core.py at dce0abc: Params, deriv, step, the observation's layout): a dynamic
 * bicycle model in road coordinates with saturating tyres, a friction circle, load transfer and
 * first-order actuators, integrated by explicit Euler steps. One state at a time; the reference's
 * vectorised calls are elementwise, so each row is computed as here.
 *
 * x[8] = s, ey, epsi, vx, vy, r, delta, a      u[2] = delta_cmd, a_cmd
 */
#ifndef FS_VEHICLE_H
#define FS_VEHICLE_H

enum { X_S, X_EY, X_EPSI, X_VX, X_VY, X_R, X_DELTA, X_A, NX };

/* the observation the network sees (fs/core.py OBS) */
enum { O_V, O_VY, O_R, O_EY, O_EPSI, O_DELTA, O_A, O_KAPPA, O_MU, O_VREF, O_PED, O_PDX, O_PY, O_PVX, O_PVY,
       O_YPARK, O_ODX, O_OV, NOBS };

struct fs_params {
    double m, Iz, lf, lr, h, Cf, Cr, tau_d, ddot_max, dmax, tau_a, amin, amax, brake_front, L;
};

/* core.NOM: the nominal vehicle of the AI's models */
extern const struct fs_params FS_NOM_PARAMS;

/* core.deriv: dx/dt and the lateral acceleration an IMU would measure */
void fs_deriv(const double x[NX], const double u[2], double mu_f, double mu_r, double kappa, double Fg,
              double Mg, const struct fs_params *p, double vfloor, double dx[NX], double *ay);

/* core.step: one explicit Euler step; a vehicle that brakes to a standstill stays there. Updates x. */
void fs_step(double x[NX], const double u[2], double dt, double mu_f, double mu_r, double kappa, double Fg,
             double Mg, const struct fs_params *p, double vfloor, double *ay);

/* core.ego_to_obs and core.obs_to_ego (s = 0) */
void fs_ego_to_obs(const double x[NX], double o[NOBS]);
void fs_obs_to_ego(const double o[NOBS], double x[NX]);

/* NumPy's clip (numpy/_core/src/umath/clip.cpp: MIN(MAX(x, lo), hi) with MAX(a, b) = a > b ? a : b and
   MIN(a, b) = a < b ? a : b) and its scalar maximum and minimum (a >= b ? a : b, a <= b ? a : b), on
   finite doubles (the reference never gives them NaN); they differ only in the sign of a zero. */
static inline double fs_clip(double v, double lo, double hi)
{
    double m = v > lo ? v : lo;
    return m < hi ? m : hi;
}

static inline double fs_max(double a, double b)
{
    return a >= b ? a : b;
}

static inline double fs_min(double a, double b)
{
    return a <= b ? a : b;
}

#endif
