/*
 * The simulated world at 1 kHz ("reality"), ported from fs/world.py at dce0abc: the road, parked cars,
 * objects (pedestrians, animals, falling loads), an oncoming car, low-friction patches, gusts, and the
 * sensors the vehicles read: the AI's slow perception (the observation) and the loop's fast signals.
 *
 * Every random draw is the reference's, in the reference's order, from the same generator
 * (default_rng(seed * 7919 + 13)): H4 replays recorded runs and compares what the sensors return.
 */
#ifndef FS_WORLD_H
#define FS_WORLD_H

#include "fs_const.h"
#include "fs_rng.h"
#include "scenario.h"
#include "vehicle.h"

/* how a run ended (world.World.end[0]); FS_END_NONE is the reference's "ok" */
enum fs_end { FS_END_NONE, FS_END_OBJECT, FS_END_PARKED, FS_END_ONCOMING, FS_END_ROAD, FS_END_SPIN };
extern const char *const FS_END_NAMES[6];      /* "ok", "object", "parked", "oncoming", "road", "spin" */

/* The fast signals of one tick (fs/fast.py): the only thing the 1 kHz loop reads of the world */
struct fs_fast {
    double zr[FS_ZN];      /* range of the nearest return per zone (RMAX: none); 2 ms old */
    double zv[FS_ZN];      /* its radial velocity (negative: closing) */
    double vw;             /* wheel speed */
    double r;              /* IMU yaw rate */
    double ay;             /* IMU lateral acceleration */
    double delta;          /* measured steering angle */
};

/* What one tick's sensing returns (world.Meas) */
struct fs_meas {
    double t;              /* the world's time */
    double obs[NOBS];      /* the AI's observation */
    double ay;             /* lateral acceleration, as the AI's perception measures it */
    double s;              /* the vehicle's s (the AI places its boxes with it) */
    int ped_id;            /* the tracked object's id; -1 if none */
    double ped_tdet;       /* when that track was born (only if ped_id >= 0) */
    struct fs_fast fast;
};

/* one entry of an object's sensor delay line (deque(maxlen=SENSOR_LAT + 1)): None or (vis, x, y, vx, vy) */
struct fs_hist_entry {
    int present, vis;
    double x, y, vx, vy;
};

struct fs_obj {
    struct fs_obj_spec spec;
    double x, y;
    int started;
    double speed, gone;
    int has_t_start;
    double t_start;
    double e0[2];          /* the track's initial velocity error, drawn when it is born */
    int has_t_det;
    double t_det;          /* first time the sensor reported it */
    int nhist, hhead;
    struct fs_hist_entry hist[FS_SENSOR_LAT + 1];
};

struct fs_world {
    const struct fs_scenario *scn;
    struct fs_params p;
    double kappa, mu_road, vref;
    double x[NX];
    int nobjs;
    struct fs_obj objs[FS_MAX_OBJS];
    int has_onc;
    double onc_front, onc_v;
    struct fs_rng rng;
    double t;              /* accumulated: t += DT, as the reference's */
    double ay;
    int end;               /* enum fs_end */
    double end_t, end_impact;
    double min_clear, max_ey, max_beta;
    int has_t_onset, has_t_det, has_t_zone;
    double t_onset, t_det, t_zone;
    int nz, zhead;         /* the zones' delay line: deque(maxlen=ZONE_LAT + 1) of (rr, zv) */
    double zr_hist[FS_ZONE_LAT + 1][FS_ZN];
    double zv_hist[FS_ZONE_LAT + 1][FS_ZN];
};

/* World(scn). The world keeps a pointer to scn, which must outlive it. */
void fs_world_init(struct fs_world *w, const struct fs_scenario *scn);

/* World.sense(): the sensors at the present tick (draws the tick's noise) */
void fs_world_sense(struct fs_world *w, struct fs_meas *m);

/* World.step(u): one tick with command u = (delta_cmd, a_cmd); then the collision and road checks */
void fs_world_step(struct fs_world *w, const double u[2]);

/* World.front(): s of the front bumper */
double fs_world_front(const struct fs_world *w);

#endif
