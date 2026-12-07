/*
 * fs_scene: one scene of the demo (PLAN.md 7.2; viewer/DESIGN.md 3 and 4), recorded from the C build on the
 * host. It runs the scene's scenario with each of the four vehicles through the host closed loop
 * (fs_run_observe, the code E2 checks), keeping what the observer is shown at every tick; then it writes
 * the scene's stream (src/sim/scene.c, which fs_rec shares on QNX: decision 37). Every text and number of the
 * stream is made there; the viewer computes nothing.
 *
 *   fs_scene SCENARIOS REFERENCE SCENE [--equiv FILE]
 *
 * SCENARIOS, REFERENCE: tests/data/scenarios-equiv.txt and reference-equiv.txt; SCENE: 1 to 5;
 * FILE: fs_equiv's lines for the same scenarios (scripts/record_scenes.sh makes them), whose digests each
 * run must equal. The stream goes to standard output, the transcript to standard error. Exit 0; 1 if a
 * run fails, its outcome is not the reference's (PLAN.md 6.4), its digest differs from FILE's, or the
 * writer refuses a line; 2 on a usage or input error. Simulated time only: nothing is timed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "run.h"
#include "scenario.h"
#include "scene.h"

int main(int argc, char **argv)
{
    const char *equiv = NULL;
    char err[256];
    int scene_no;
    if (argc < 4 || (scene_no = atoi(argv[3])) < 1 || scene_no > 5) {
        fprintf(stderr, "usage: fs_scene SCENARIOS REFERENCE SCENE(1-5) [--equiv FILE]\n");
        return 2;
    }
    for (int a = 4; a < argc; a++) {
        if (strcmp(argv[a], "--equiv") == 0 && a + 1 < argc) {
            equiv = argv[++a];
        } else {
            fprintf(stderr, "fs_scene: unknown argument %s\n", argv[a]);
            return 2;
        }
    }
    /* the scene's scenario (scene_text.h) */
    static struct fs_scenario scn;
    const char *cls;
    long seed;
    scene_def(scene_no, &cls, &seed);
    int r = fs_scenario_find(argv[1], cls, seed, &scn, err, sizeof err);
    if (r != 1) {
        fprintf(stderr, "fs_scene: %s %ld: %s\n", cls, seed, r == 0 ? "not in the scenarios" : err);
        return 2;
    }
    if (scene_begin(scene_no, &scn) != 0) return 2;

    /* the four runs, each through the observer */
    for (int i = 0; i < 4; i++) {
        if (fs_run_observe(&scn, i, scene_out(i), scene_us(i), NULL, scene_observe, scene_observer(i)) != 0 ||
            scene_veh_done(i) != 0) {
            fprintf(stderr, "fs_scene: the run of %s failed\n", FS_VEHICLE_NAMES[i]);
            return 1;
        }
    }
    return scene_write(stdout, SC_SRC_HOST, argv[2], equiv);
}
