/*
 * The two brake rules of the demo, ported from fs/rules.py at dce0abc (BrakeTTC, SegTracker,
 * ttc_trigger): brake-lane (the quiet rule) and brake-ttc-hand (the jumpy rule). Both run in the 1 kHz
 * loop on fast signals only, on top of the AI alone's held command (hold.h):
 *
 *   - the corridor runs along the lane at the vehicle's present lateral position: the heading and the
 *     lateral position come from the AI's last observation, carried forward with the yaw rate and the
 *     wheel speed (lane_pose);
 *   - a return in the corridor with a time to collision within the stopping time plus 0.5 s, for
 *     3 ticks, triggers full braking (-10 m/s^2); brake-ttc-hand also predicts a return's lateral
 *     motion from its inner edge's zone crossings;
 *   - braking ends when the AI's first command made after the trigger arrives; then the rule is
 *     disarmed for 1 s.
 */
#ifndef FS_RULES_H
#define FS_RULES_H

#include "fs_const.h"
#include "hold.h"
#include "world.h"

#define FS_MAX_TRACKS FS_ZN            /* at most one segment per zone */
#define FS_MAX_CROSS 384               /* crossings within HIST: at most one per tick (301) */

enum { FS_RULE_LANE, FS_RULE_TTC_HAND };

struct fs_cross {
    double t, y;
    int dir;
};

/* rules.Track: a return's segment of zones, followed by its inner edge */
struct fs_track {
    double x, y;
    int side, edge, i0, i1, far;
    int c0, nc;                        /* the crossings: a ring of FS_MAX_CROSS from c0 */
    struct fs_cross cross[FS_MAX_CROSS];
};

/* rules.SegTracker: the tracks in their order (indices into a fixed pool) */
struct fs_segtrack {
    int n;
    int order[FS_MAX_TRACKS];
    int in_use[FS_MAX_TRACKS];
    struct fs_track pool[FS_MAX_TRACKS];
};

struct fs_rule {
    int variant;                       /* FS_RULE_LANE or FS_RULE_TTC_HAND */
    int predict;                       /* lateral motion (brake-ttc-hand) */
    struct fs_segtrack trk;
    int cnt;                           /* ticks the trigger has held */
    int has_trig;
    double t_trig, t_last, disarm;
    int has_first_trig;
    double first_trig;                 /* log['trig']: the first trigger's time */
    double yaw, dist, C, S;            /* integrated yaw rate, wheel-speed travel and its components */
    int nlog, cap;                     /* one entry per tick since the run's start */
    double *log_yaw, *log_dist, *log_C, *log_S;
};

/* cap: the most ticks of the run (the logs' size); the caller gives four arrays of cap doubles */
void fs_rule_init(struct fs_rule *r, int variant, int cap, double *log_yaw, double *log_dist, double *log_C,
                  double *log_S);

/* BrakeTTC.fast at loop time t: the AI alone's command (u, from fs_normal_fast) with the rule applied */
void fs_rule_fast(struct fs_rule *r, const struct fs_hold *h, double t, const struct fs_fast *f, double u[2]);

/* for the tests: segments(zr), lane_pose(), SegTracker.vlat(), ttc_trigger() */
int fs_segments(const double zr[FS_ZN], int seg[FS_ZN][2]);
void fs_rule_lane_pose(const struct fs_rule *r, const struct fs_hold *h, double *psi, double *ey);
int fs_track_vlat(const struct fs_track *tr, double t, double *vl);
int fs_ttc_trigger(const struct fs_segtrack *trk, double t, const struct fs_fast *f, double mu, double psi,
                   int predict);

#endif
