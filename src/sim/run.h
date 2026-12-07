/*
 * One scenario with one vehicle in closed loop on the host, as fs/run.py runs it at dce0abc (sense,
 * the vehicle's tick, step, until the world ends or the scenario's ticks run out), built from the same
 * parts as the QNX processes: the world (fs_sim), the AI's cycle and its timing (fs_ai, fs_sched.h) and the
 * vehicle's loop (fs_loop). It is E2 of PLAN.md 6.2 and the host tests H10 and H12.
 */
#ifndef FS_RUN_H
#define FS_RUN_H

#include <stdint.h>

#include "scenario.h"
#include "world.h"

enum { FS_VEH_NORMAL, FS_VEH_LANE, FS_VEH_TTC_HAND, FS_VEH_FORESIGHT, FS_NVEH };
extern const char *const FS_VEHICLE_NAMES[FS_NVEH];   /* the reference's names: "normal", "brake-lane", ... */

/* the vehicle's index for a reference name; -1 if none */
int fs_vehicle_index(const char *name);

#define FS_MAX_EVENTS 64

/* fs/run.py's outcome record, and for the brake rules the ticks at which they triggered and released */
struct fs_outcome {
    int end;                 /* enum fs_end */
    double t_end;            /* the world's time at the end; n * DT for a run to the scenario's end */
    double impact;
    int hard_ms, brake3_ms;  /* longest runs of applied a <= -5 and <= -3 m/s^2, in ticks */
    int has_trig;
    double trig;             /* a brake rule's first trigger (log['trig']) */
    double v_end;
    int n;                   /* ticks run */
    int ntrig, nrel;
    int trig_k[FS_MAX_EVENTS], rel_k[FS_MAX_EVENTS];
    uint64_t digest;         /* FNV-1a over the applied commands of every tick, then the final state (E4) */
    long modes[6];           /* foresight: ticks in each of its loop's modes (reflex_tick.h) */
    int nreflex, nmodel;     /* foresight: reflexes adopted, and of those with a fit */
    int rows_min, rows_max;  /* foresight: the fewest and most rows of an adopted reflex (fs_stall_slots) */
};

/* the digest of a run: its applied commands, tick by tick, then the world's final state */
uint64_t fs_run_digest(double (*us)[2], int n, const double x[NX]);

/* Runs scn with the vehicle; us, if given, receives the applied command of every tick (n_ticks rows);
   modes, if given and the vehicle is foresight, its loop's mode at every tick. Returns 0, or -1 if memory
   is short or foresight's AI exceeds a bound of this build. */
int fs_run(const struct fs_scenario *scn, int vehicle, struct fs_outcome *out, double (*us)[2]);
int fs_run_modes(const struct fs_scenario *scn, int vehicle, struct fs_outcome *out, double (*us)[2],
                 unsigned char *modes);

struct fs_hold;
struct fs_rule;
struct fs_fore;

/* What an observer is shown of a run (viewer/DESIGN.md 7): once per tick, after the tick's command is
   computed and before the world's step, and once after the loop. Every pointer is to the run's own state,
   valid only during the call, and must not be changed through. The view adds nothing to the run: the run
   computes the same bits with an observer as without one (tests/host/test_observe.c). */
struct fs_tick_view {
    int k;                         /* the tick; on the final call, the ticks run (out->n) */
    int final;                     /* 0 at a tick; 1 on the call after the loop */
    double t;                      /* the tick's time, k * DT; on the final call, the world's time */
    const struct fs_world *w;      /* the world before this tick's step; on the final call, after the last */
    const struct fs_meas *m;       /* this tick's sensing; NULL on the final call */
    const struct fs_hold *hold;    /* the held command, after this tick's adoptions */
    const struct fs_rule *rule;    /* a brake rule's state after this tick; NULL for the other vehicles */
    const struct fs_fore *loop;    /* foresight's loop after this tick; NULL for the other vehicles */
    int mode;                      /* foresight's loop mode at this tick (FS_MODE_*); -1 otherwise and when final */
    double u[2];                   /* the command applied at this tick; on the final call, the last one applied */
    int dead;                      /* the AI is dead at this tick: from the kill's tick until the restart time */
    int ncmd, nreflex;             /* AI commands and (foresight) reflexes adopted at this tick */
    int has_next;                  /* something computed is still to be released after this tick */
    double next_rel;               /* then the earliest release time */
};

typedef void (*fs_tick_fn)(const struct fs_tick_view *v, void *ctx);

/* fs_run_modes with an observer: fn(view, ctx) at every tick and once after the loop (not on an error);
   fn NULL is fs_run_modes */
int fs_run_observe(const struct fs_scenario *scn, int vehicle, struct fs_outcome *out, double (*us)[2],
                   unsigned char *modes, fs_tick_fn fn, void *ctx);

/* foresight's AI's worker threads in this process (default 1); before the first foresight run */
void fs_run_ai_threads(int threads);

#endif
