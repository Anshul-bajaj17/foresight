/*
 * A scenario as tools/export_scenarios.py writes it (PLAN.md 1.4): the frozen generator's output with
 * everything the reference's World derives from it already computed in Python, every number a
 * hexadecimal float, so the C world starts from the reference's very bits.
 */
#ifndef FS_SCENARIO_H
#define FS_SCENARIO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "vehicle.h"

/* bounds of this build; the equivalence set needs at most 33 cars, 1 object, 35 boxes, 12,068 ticks */
#define FS_MAX_CARS 64
#define FS_MAX_OBJS 4
#define FS_MAX_BOXES (FS_MAX_CARS + 8)
#define FS_MAX_TICKS 20000

/* world.Obj's arguments; ux, uy are math.sin(theta), math.cos(theta) as the reference computed them */
struct fs_obj_spec {
    int id;
    double x, y, r, ux, uy, vmax, acc, v0;
    int has_trig_dx, has_trig_t, has_travel;
    double trig_dx, trig_t, travel;
    int appear;
};

struct fs_scenario {
    char cls[16];
    long seed;
    double T;
    int n_ticks;                       /* int(round(T / DT)) */
    double phase, vref, mu, kappa, delta0;
    double u0[2];                      /* the held command before the AI's first one */
    uint64_t rng_seed;                 /* the world's generator: seed * 7919 + 13 */
    struct fs_params p;                /* the world's vehicle (the AI's model error) */
    double x0[NX];
    int has_yin;
    double yin;
    int ncars;
    double cars[FS_MAX_CARS][4];       /* x0 x1 y0 y1 */
    int nobjs;
    struct fs_obj_spec objs[FS_MAX_OBJS];
    int has_onc;
    double onc_front, onc_v;
    int has_patch;
    double patch_s0, patch_len, patch_mu;
    int has_gust;
    double gust_t0, gust_dur, gust_rise, gust_F, gust_arm;
    int has_kill;
    double t_kill, t_restart;
    int nboxes;
    double boxes[FS_MAX_BOXES][4];     /* what the range sensor can hit: x0 x1 y0 y1 */
};

/* Reads the next scenario from f, skipping comment lines. Returns 1 when one was read, 0 at the end of
   the file, -1 when it is malformed or exceeds a bound (err says why). */
int fs_scenario_read(FILE *f, struct fs_scenario *s, char *err, size_t nerr);

/* Finds cls and seed in the file at path; 1 if found, 0 if not, -1 on an error (err says why). */
int fs_scenario_find(const char *path, const char *cls, long seed, struct fs_scenario *s, char *err, size_t nerr);

#endif
