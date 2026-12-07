/*
 * The loop's held AI command (fs/drivers.py Driver, fs/foresight2.py Normal2 and cstop_law at dce0abc).
 */
#include "hold.h"

#include <math.h>

#include "fs_const.h"

void fs_hold_init(struct fs_hold *h, const struct fs_scenario *scn)
{
    h->cmd[0] = scn->u0[0];
    h->cmd[1] = scn->u0[1];
    h->cmd_obs_t = -1.0;
    h->has_meas = 0;
    h->meas = (struct fs_cmd_pub){{0.0, 0.0}, 0.0, 0.0, 0.0, 0.0, 0.0};
    h->last_out_t = 0.0;
    h->t_start = scn->phase;
    h->k0 = scn->kappa;
    h->mu0 = scn->mu;
}

int fs_cmd_ok(const struct fs_cmd_pub *p, double t)
{
    /* the comparisons are false for NaN, so a NaN in u or t_obs fails them as well */
    return p->u[0] >= -FS_CMD_STEER_MAX && p->u[0] <= FS_CMD_STEER_MAX && p->u[1] >= FS_CMD_ACC_MIN &&
           p->u[1] <= FS_CMD_ACC_MAX && p->t_obs >= 0.0 && p->t_obs <= t && isfinite(p->kappa) && isfinite(p->mu) &&
           isfinite(p->epsi) && isfinite(p->ey);
}

int fs_hold_adopt(struct fs_hold *h, double t, const struct fs_cmd_pub *p)
{
    if (!fs_cmd_ok(p, t)) return 0;
    /* self.cmd_obs_t, self.cmd, self.cmd_meas = payload; self.last_out_t = t */
    h->cmd_obs_t = p->t_obs;
    h->cmd[0] = p->u[0];
    h->cmd[1] = p->u[1];
    h->meas = *p;
    h->has_meas = 1;
    h->last_out_t = t;
    return 1;
}

void fs_hold_road(const struct fs_hold *h, double *kappa, double *mu)
{
    if (h->has_meas) {
        *kappa = h->meas.kappa;
        *mu = h->meas.mu;
    } else {
        *kappa = h->k0;
        *mu = h->mu0;
    }
}

void fs_cstop_law(double v, double r, double kappa, double u[2])
{
    /* v = max(v, 0.0); d = (NOM.L + K_US * v * v) * kappa - 0.1 * (r - v * kappa) */
    v = 0.0 > v ? 0.0 : v;
    double d = (FS_NOM_L + FS_K_US * v * v) * kappa - 0.1 * (r - v * kappa);
    /* float(np.clip(d, -0.5, 0.5)) */
    double m = d > -0.5 ? d : -0.5;
    u[0] = m < 0.5 ? m : 0.5;
    u[1] = -4.0;
}

void fs_normal_fast(const struct fs_hold *h, double t, const struct fs_fast *f, double u[2])
{
    if (fs_hold_silent(h, t)) {
        double kappa, mu;
        fs_hold_road(h, &kappa, &mu);
        fs_cstop_law(f->vw, f->r, kappa, u);       /* cstop(m.fast, self.road()[0]) */
        return;
    }
    u[0] = h->cmd[0];
    u[1] = h->cmd[1];
}
