/*
 * fs_rec's records into scenes (decision 37), shared by fs_rec on QNX (fs_rec.c) and its host check (rec_host.c).
 * Pure C11, no QNX headers.
 */
#ifndef FS_REC_H
#define FS_REC_H

#include <stdio.h>

#include "truth.h"

struct rec {
    const char *scenarios, *reference;  /* tests/data/scenarios-equiv.txt and reference-equiv.txt */
    FILE *out;                          /* the streams, each scene's when its four runs are complete */
    int source;                         /* SC_SRC_HOST or SC_SRC_QNX (scene.h) */
    int run;                            /* the run whose scene is open; 0: none */
    int ndone;                          /* of its vehicles, those whose run is complete */
    int scenes, failed;                 /* scenes written, and of them those whose transcript says FAILED */
};

/* Takes one record of the truth object: a new run opens its scene (one of the five, scene_text.h; any other is an
   error), and a run's scene is written once the run of each of its four vehicles is complete. 0, or -1 with a
   message on standard error (a record out of place, a run that is not a scene's, a scene that could not be
   written). */
int rec_take(struct rec *rc, const struct fs_truth *r);

/* At the end of the batch: 0 if no scene is left open and every scene written passed, else -1 */
int rec_end(struct rec *rc);

#endif
