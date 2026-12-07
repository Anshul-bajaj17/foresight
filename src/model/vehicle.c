/*
 * The vehicle model, ported from fs/core.py (dce0abc): deriv, step, ego_to_obs, obs_to_ego. Every
 * expression keeps the reference's operands and their order (PLAN.md 6.5); the comments quote it.
 */
#include "vehicle.h"

#include <math.h>

#include "fs_const.h"
#include "fs_math.h"

const struct fs_params FS_NOM_PARAMS = {
    FS_NOM_M, FS_NOM_IZ, FS_NOM_LF, FS_NOM_LR, FS_NOM_H, FS_NOM_CF, FS_NOM_CR, FS_NOM_TAU_D, FS_NOM_DDOT_MAX,
    FS_NOM_DMAX, FS_NOM_TAU_A, FS_NOM_AMIN, FS_NOM_AMAX, FS_NOM_BRAKE_FRONT, FS_NOM_L,
};

void fs_deriv(const double x[NX], const double u[2], double mu_f, double mu_r, double kappa, double Fg,
              double Mg, const struct fs_params *p, double vfloor, double dx[NX], double *ay)
{
    const double G = FS_G;
    double ey = x[X_EY], ep = x[X_EPSI], vx = x[X_VX], vy = x[X_VY], r = x[X_R], d = x[X_DELTA],
           a = x[X_A];
    double dcmd = u[0], acmd = u[1];
    /* dd = np.clip((np.clip(dcmd, -p.dmax, p.dmax) - d) / p.tau_d, -p.ddot_max, p.ddot_max) */
    double dd = fs_clip((fs_clip(dcmd, -p->dmax, p->dmax) - d) / p->tau_d, -p->ddot_max, p->ddot_max);
    /* da = (np.clip(acmd, p.amin, p.amax) - a) / p.tau_a */
    double da = (fs_clip(acmd, p->amin, p->amax) - a) / p->tau_a;
    double mu_avg = 0.5 * (mu_f + mu_r);
    double a_lt = fs_max(a, -mu_avg * G);
    /* Fzf = p.m * (G * p.lr - a_lt * p.h) / p.L;  Fzr = p.m * (G * p.lf + a_lt * p.h) / p.L */
    double Fzf = p->m * (G * p->lr - a_lt * p->h) / p->L;
    double Fzr = p->m * (G * p->lf + a_lt * p->h) / p->L;
    double Fx = p->m * a;
    double Fxf = Fx < 0 ? p->brake_front * Fx : Fx;
    double Fxr = Fx < 0 ? (1 - p->brake_front) * Fx : 0.0;
    double lim_f = mu_f * Fzf, lim_r = mu_r * Fzr;
    Fxf = fs_clip(Fxf, -0.98 * lim_f, 0.98 * lim_f);
    Fxr = fs_clip(Fxr, -0.98 * lim_r, 0.98 * lim_r);
    /* Fyf_max = np.sqrt(np.maximum(lim_f ** 2 - Fxf ** 2, (0.2 * lim_f) ** 2)) */
    double q_f = 0.2 * lim_f, q_r = 0.2 * lim_r;
    double Fyf_max = sqrt(fs_max(lim_f * lim_f - Fxf * Fxf, q_f * q_f));
    double Fyr_max = sqrt(fs_max(lim_r * lim_r - Fxr * Fxr, q_r * q_r));
    double vxe = fs_max(vx, vfloor);
    /* af = d - np.arctan2(vy + p.lf * r, vxe);  ar = -np.arctan2(vy - p.lr * r, vxe) */
    double af = d - fs_atan2(vy + p->lf * r, vxe);
    double ar = -fs_atan2(vy - p->lr * r, vxe);
    /* Fyf = Fyf_max * np.tanh(p.Cf * af / Fyf_max) */
    double Fyf = Fyf_max * fs_tanh(p->Cf * af / Fyf_max);
    double Fyr = Fyr_max * fs_tanh(p->Cr * ar / Fyr_max);
    double cd = fs_cos(d), sd = fs_sin(d);
    double Fxb = Fxf * cd - Fyf * sd + Fxr;
    double Fyb = Fxf * sd + Fyf * cd + Fyr + Fg;
    double dvx = Fxb / p->m + vy * r;
    double dvy = Fyb / p->m - vx * r;
    /* dr = (p.lf * (Fxf * sd + Fyf * cd) - p.lr * Fyr + Mg) / p.Iz */
    double dr = (p->lf * (Fxf * sd + Fyf * cd) - p->lr * Fyr + Mg) / p->Iz;
    /* below 2 m/s blend toward a kinematic model */
    double w = fs_clip(vx - 1.0, 0.0, 1.0);
    double rk = vx * fs_tan(d) / p->L;
    dvy = w * dvy + (1 - w) * (p->lr * rk - vy) / 0.05;
    dr = w * dr + (1 - w) * (rk - r) / 0.05;
    double ce = fs_cos(ep), se = fs_sin(ep);
    double ds = (vx * ce - vy * se) / (1 - kappa * ey);
    double dey = vx * se + vy * ce;
    double dep = r - kappa * ds;
    dx[X_S] = ds;
    dx[X_EY] = dey;
    dx[X_EPSI] = dep;
    dx[X_VX] = dvx;
    dx[X_VY] = dvy;
    dx[X_R] = dr;
    dx[X_DELTA] = dd;
    dx[X_A] = da;
    *ay = Fyb / p->m;
}

void fs_step(double x[NX], const double u[2], double dt, double mu_f, double mu_r, double kappa, double Fg,
             double Mg, const struct fs_params *p, double vfloor, double *ay)
{
    double dx[NX];
    int stop;
    fs_deriv(x, u, mu_f, mu_r, kappa, Fg, Mg, p, vfloor, dx, ay);
    for (int i = 0; i < NX; i++) x[i] = x[i] + dt * dx[i];      /* x = x + dt * dx */
    stop = (x[X_VX] < 0.05) && (x[X_A] <= 0);
    x[X_VX] = fs_max(x[X_VX], 0.0);
    if (stop) {
        x[X_VY] = 0.0;
        x[X_R] = 0.0;
    }
}

void fs_ego_to_obs(const double x[NX], double o[NOBS])
{
    o[O_V] = x[X_VX];
    o[O_VY] = x[X_VY];
    o[O_R] = x[X_R];
    o[O_EY] = x[X_EY];
    o[O_EPSI] = x[X_EPSI];
    o[O_DELTA] = x[X_DELTA];
    o[O_A] = x[X_A];
}

void fs_obs_to_ego(const double o[NOBS], double x[NX])
{
    x[X_S] = 0.0;
    x[X_EY] = o[O_EY];
    x[X_EPSI] = o[O_EPSI];
    x[X_VX] = o[O_V];
    x[X_VY] = o[O_VY];
    x[X_R] = o[O_R];
    x[X_DELTA] = o[O_DELTA];
    x[X_A] = o[O_A];
}
