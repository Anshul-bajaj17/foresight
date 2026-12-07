/*
 * The loop's held AI command, ported from fs/drivers.py (Driver: on_output, silent) and fs/foresight2.py
 * (Normal2: road, fast; cstop_law) at dce0abc: the AI alone's loop, which the brake rules and foresight
 * build on. The AI publishes its command; the loop adopts it at its release tick and holds it; after
 * the watchdog (0.25 s without a command) it makes the controlled stop from fast signals.
 *
 * Two checks go beyond the reference (PLAN.md decisions 61 and 62); neither fires in any of the 1,204 runs of the
 * equivalence set, whose digests are those of the build without them:
 *   - a command that is not usable (fs_cmd_ok) is rejected and counts as no command;
 *   - foresight's loop counts its AI late before its first command too, 150 ms after the AI's first cycle
 *     (fs_hold_late), where the reference never does.
 */
#ifndef FS_HOLD_H
#define FS_HOLD_H

#include "fs_const.h"
#include "scenario.h"
#include "world.h"

/* What an AI publishes with its command (the reference's 'cmd' output): the command, the time of the
   observation it was computed from, and the parts of that observation the loops read (Normal2.road
   reads kappa and mu; the brake rules' lane_pose reads kappa, epsi and ey) */
struct fs_cmd_pub {
    double u[2];
    double t_obs;
    double kappa, mu, epsi, ey;
};

/* The range of the AI's command: its network's output, 0.5 tanh(z0) rad and 6 tanh(z1) - 4 m/s^2 (net.c), which
   is also the nominal vehicle's limits (FS_NOM_DMAX, FS_NOM_AMIN, FS_NOM_AMAX) */
#define FS_CMD_STEER_MAX 0.5
#define FS_CMD_ACC_MIN (-10.0)
#define FS_CMD_ACC_MAX 2.0

struct fs_hold {
    double cmd[2];         /* the held command; the scenario's u0 before the AI's first */
    double cmd_obs_t;      /* its observation's time; -1.0 before the first */
    int has_meas;          /* a command has been adopted (cmd_meas is not None) */
    struct fs_cmd_pub meas;
    double last_out_t;     /* when the last command was adopted; 0.0 at the start */
    double t_start;        /* the AI's first cycle, the scenario's phase (fs_hold_late; decision 62) */
    double k0, mu0;        /* the scenario's road, until the first command */
};

void fs_hold_init(struct fs_hold *h, const struct fs_scenario *scn);

/* Decision 61, beyond the reference: whether p is a usable command at loop time t: each of its seven numbers
   finite, the command within the range above, and its observation's time within [0, t] */
int fs_cmd_ok(const struct fs_cmd_pub *p, double t);

/* Driver.on_output for a command, at loop time t, if fs_cmd_ok: 1 if it is adopted. A command that is not usable
   is rejected (0): the hold is left as it was, so it counts as no command (the AI is late or silent as if it had
   published nothing) */
int fs_hold_adopt(struct fs_hold *h, double t, const struct fs_cmd_pub *p);

/* Driver.silent: t - last_out_t > WATCHDOG */
static inline int fs_hold_silent(const struct fs_hold *h, double t)
{
    return t - h->last_out_t > FS_WATCHDOG;
}

/* Foresight's loop (reflex_tick.c): the AI is late when it has given no command for 150 ms since its last one
   (fs/reflex.py: stall = t - last_out_t > P + 0.05); before its first command, beyond the reference (decision
   62), when 150 ms have passed since its first cycle, 50 ms after its first command was due */
static inline int fs_hold_late(const struct fs_hold *h, double t)
{
    double since = h->cmd_obs_t >= 0.0 ? h->last_out_t : h->t_start;
    return t - since > FS_P + 0.05;
}

/* Normal2.road: the curvature and friction of the held command's observation */
void fs_hold_road(const struct fs_hold *h, double *kappa, double *mu);

/* cstop_law(v, r, kappa): the controlled stop from fast signals, -4 m/s^2 */
void fs_cstop_law(double v, double r, double kappa, double u[2]);

/* Normal2.fast: the controlled stop when the AI is silent, else the held command */
void fs_normal_fast(const struct fs_hold *h, double t, const struct fs_fast *f, double u[2]);

#endif
