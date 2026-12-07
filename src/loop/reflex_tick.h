/*
 * Foresight's 1 kHz loop (fs/reflex.py at dce0abc: Foresight3._fast, History), on top of the AI alone's
 * held command (hold.h). Every tick, from fast signals only:
 *
 *   - a zone deviates when its range is below the reflex's threshold for 3 ticks (until 10 ticks above
 *     it), or when its return moves on its own (radial speed less the vehicle's, smoothed over 5 ticks,
 *     at least 0.3 m/s, not closing like the oncoming car) for 3 ticks;
 *   - no deviating zone: the AI's command (mode 0);
 *   - a hazard inside the reflex's envelope: the AI's command plus the reflex's output, which steers,
 *     and brakes harder only for a hazard in the path (mode 1);
 *   - outside the envelope (or after leaving it, until 20 ticks back inside): full braking for a hazard
 *     in the path that the AI does not track (mode 2); the AI's own command for one not in the path or
 *     tracked (mode 3);
 *   - the AI late (no command for 150 ms after its last): the controlled stop at once, and full braking
 *     for a hazard in the path while the last reflex's thresholds are valid (1.0 s after its
 *     observation); the reflex itself is not used. No valid reflex: the controlled stop when the AI is
 *     late (mode 5), else the AI's command (mode 0).
 *
 * The tick allocates nothing; its loops have fixed bounds (60 zones, a history of at most 51 ticks).
 */
#ifndef FS_REFLEX_TICK_H
#define FS_REFLEX_TICK_H

#include "fs_const.h"
#include "hold.h"
#include "reflex.h"
#include "world.h"

#define FS_HIST_CAP 64                 /* the history's ring: 50 ms is at most 51 ticks */

enum { FS_MODE_AI = 0, FS_MODE_REFLEX = 1, FS_MODE_BRAKE = 2, FS_MODE_HOLD = 3, FS_MODE_STOP = 5 };

struct fs_hist_ent {
    double t;
    int has;
    double x, ylo, yhi, rho;
};

/* reflex.History: the last 50 ms of the hazard's snapshots */
struct fs_history {
    int n, head;                       /* entries, oldest at head */
    struct fs_hist_ent e[FS_HIST_CAP];
    int has_last;                      /* last: (t, x, ylo) of the last tick with a hazard */
    double last_t, last_x, last_ylo;
};

struct fs_fore {
    const struct fs_reflex *R;         /* the reflex in use: the loop's own copy; NULL before the first */
    double s_cum, psi_cum;             /* wheel-speed travel and integrated yaw rate since the start */
    int nlog, cap;
    double *s_log, *psi_log;           /* their value at every tick of the run (the caller's arrays) */
    int devcnt[FS_ZN], abovecnt[FS_ZN], movcnt[FS_ZN], movoff[FS_ZN];
    double rho_ema[FS_ZN], zr_prev[FS_ZN];
    int incnt;                         /* ticks inside the envelope */
    double last_hz;                    /* the last tick with a hazard */
    struct fs_history hist;
    int has_t_first;
    double t_first;                    /* the start of the hazard's segment */
    int has_event, ev_left;            /* a hazard event is open; it has left the envelope */
    long out_env;                      /* counts, as the reference's */
    int max_hist, max_nz;
};

/* Foresight3.__init__ (the loop's part); s_log and psi_log hold cap ticks (the run's length) */
void fs_fore_init(struct fs_fore *F, int cap, double *s_log, double *psi_log);

/* on_output for a reflex: R is used from this tick (it must stay unchanged while in use) */
void fs_fore_adopt(struct fs_fore *F, const struct fs_reflex *R);

/* Foresight3._fast at loop time t: the command u, and the mode (FS_MODE_*) as the return value */
int fs_fore_fast(struct fs_fore *F, const struct fs_hold *hold, double t, const struct fs_fast *f, double u[2]);

#endif
