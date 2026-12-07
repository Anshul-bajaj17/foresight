/*
 * The scene's stream (viewer/DESIGN.md 3 and 4), shared by fs_scene (the host: src/sim/scene_main.c) and fs_rec
 * (QNX: src/rec/fs_rec.c; its host check src/rec/rec_host.c). One scene at a time:
 *
 *   scene_begin(no, scenario)            the scene (1 to 5, scene_text.h) and its scenario
 *   each vehicle's ticks, either
 *     fs_run_observe(..., scene_us(v), NULL, scene_observe, scene_observer(v))   (fs_scene: the host closed loop)
 *     or scene_take(record) for each record of the truth object, then scene_outcome_from_truth(v)   (fs_rec)
 *   scene_veh_done(v)                    for each of the four, once its run is complete
 *   scene_write(out, source, reference, equiv)
 *
 * scene_write() writes the stream to out and its transcript to standard error, and returns fs_scene's status: 0;
 * 1 if a run's outcome is not the reference's (PLAN.md 6.4), its digest differs from fs_equiv's lines (equiv, if
 * given), the writer refuses a line or the stream cannot be written; 2 if the reference cannot be read. The texts
 * that say where the scene was recorded follow source (SC_SRC_HOST, SC_SRC_QNX); nothing else does.
 */
#ifndef FS_SCENE_H
#define FS_SCENE_H

#include <stdio.h>

#include "run.h"
#include "scenario.h"
#include "truth.h"

enum { SC_SRC_HOST, SC_SRC_QNX };

/* the number (1 to 5) of the scene whose scenario is cls seed; 0 if none */
int scene_of(const char *cls, long seed);

/* p.c9's text (scene 4): SC_C9_FMT with its four times made by feed_fixed with three decimals, never by the C
   library's printf (viewer/DESIGN.md 3.5 and 3.7, PLAN.md decision 50). As snprintf: it writes at most n bytes,
   terminated, and returns the length of the whole text */
int scene_c9_text(char *out, size_t n, double t_kill, double t_restart, double t_cmd, const char *hazard,
                  double t_seen, const char *when);
/* scene no's (1 to 5) scenario: its class and seed */
void scene_def(int no, const char **cls, long *seed);

/* the scene no and its scenario (which must be the scene's); prints its first transcript line. 0, or -1 */
int scene_begin(int no, const struct fs_scenario *scn);

/* fs_scene: fs_run_observe's observer for vehicle v (ctx: scene_observer(v)), its commands and its outcome */
void scene_observe(const struct fs_tick_view *v, void *ctx);
void *scene_observer(int vehicle);
double (*scene_us(int vehicle))[2];
struct fs_outcome *scene_out(int vehicle);

/* fs_rec: one record of the truth object (truth.h): 0, or -1 if it is not one of this scene's or comes twice */
int scene_take(const struct fs_truth *r);
/* fs_rec: 1 once every tick of the vehicle's run and its final record have come */
int scene_veh_complete(int vehicle);
/* fs_rec: the vehicle's outcome from its records, as run.c makes it (scene_out): 0, or -1 */
int scene_outcome_from_truth(int vehicle);

/* the vehicle's run is complete and its outcome is in scene_out(v): 0, or -1 */
int scene_veh_done(int vehicle);

int scene_write(FILE *out, int source, const char *ref_path, const char *equiv_path);

#endif
