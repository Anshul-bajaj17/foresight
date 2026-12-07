/*
 * fs_rec: the recorder (PLAN.md 2.1, decision 37). It gives up root first (fs_not_root(FS_WHO_REC): user 984, type
 * fs_rec_t, no ability), then maps the truth object (/fs-truth, truth.h) read-only and its own object (/fs-rec),
 * which fs_sim made as root for fs_rec's group, and takes every record fs_sim writes there while it records (fs_sim
 * -T, step mode), in order, saying in /fs-rec how many it has taken, so that fs_sim writes over none it has not.
 * Each run of the batch must be one of the five scenes (scene_text.h): once its four vehicles' runs are complete it
 * writes the scene's stream with the code fs_scene uses on the host (src/sim/scene.c, feed.c), with the texts of a
 * recording on QNX (scene_text.h, decision 36, F-Q1). So a QNX run's stream equals the host build's for the same
 * scenario byte for byte, apart from the texts that say where it was recorded; scripts/record_scenes_qnx.sh checks
 * it, and adds the identity of the build and of its E3 and E4 runs to each scene line.
 *
 *   fs_rec -s SCENARIOS -r REFERENCE
 *
 * SCENARIOS, REFERENCE: scenarios-equiv.txt and reference-equiv.txt. The streams go to standard output, one scene
 * after another in the order of the runs, and the transcripts to standard error. It ends once fs_sim says the batch
 * is over and every record is taken; if 60 s pass with no new record, it ends with status 1 (fs_sim ended without
 * saying so). Exit 0; 1 if a record is out of place, a run is not a scene's, or a scene's transcript says FAILED (a
 * run's outcome not the reference's); 2 on a usage error. Nothing is timed.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "privilege.h"
#include "rec.h"
#include "scene.h"
#include "shm.h"
#include "truth.h"

#define REC_GUARD_S 60                 /* no new record for this long: fs_sim has ended without saying so */

static int die(const char *what)
{
    fprintf(stderr, "fs_rec: %s: %s\n", what, strerror(errno));
    return 1;
}

int main(int argc, char **argv)
{
    const char *scen = NULL, *ref = NULL;
    int opt, bad = 0;
    while ((opt = getopt(argc, argv, "s:r:")) != -1) {
        if (opt == 's') scen = optarg;
        else if (opt == 'r') ref = optarg;
        else bad = 1;
    }
    if (bad || !scen || !ref || optind != argc) {
        fprintf(stderr, "usage: fs_rec -s SCENARIOS -r REFERENCE\n");
        return 2;
    }
    /* not root from here on (PLAN.md 5.1; privilege.h): what follows is done as user 984, in its group */
    if (fs_not_root(FS_WHO_REC) != 0) return 1;

    const struct fs_truth_obj *truth = fs_shm_open_ro(FS_TRUTH_NAME, sizeof *truth, 20000);
    if (!truth) return die(FS_TRUTH_NAME);
    struct fs_recack_obj *ack = NULL;
    struct timespec ten_ms = {0, 10000000L};
    for (int i = 0; i < 2000 && !(ack = fs_shm_open_rw(FS_RECACK_NAME, sizeof *ack)); i++) nanosleep(&ten_ms, NULL);
    if (!ack) return die(FS_RECACK_NAME);
    if (truth->magic != FS_TRUTH_MAGIC || truth->version != FS_OBJ_VERSION || ack->magic != FS_RECACK_MAGIC ||
        ack->version != FS_OBJ_VERSION) {
        fprintf(stderr, "fs_rec: %s or %s has the wrong magic number or version\n", FS_TRUTH_NAME, FS_RECACK_NAME);
        return 1;
    }
    if (!atomic_load_explicit(&truth->recording, memory_order_acquire)) {
        fprintf(stderr, "fs_rec: fs_sim does not record (fs_sim -T): nothing to take\n");
        return 1;
    }
    atomic_store_explicit(&ack->ready, 1, memory_order_release);

    struct rec rc = {scen, ref, stdout, SC_SRC_QNX, 0, 0, 0, 0};
    struct timespec one_ms = {0, 1000000L};
    int64_t i = 0;
    int rcode = 0;
    for (;;) {
        /* the next record, or the batch's end */
        time_t since = time(NULL);
        int64_t w;
        while ((w = atomic_load_explicit(&truth->written, memory_order_acquire)) <= i) {
            if (atomic_load_explicit(&truth->over, memory_order_acquire) &&
                atomic_load_explicit(&truth->written, memory_order_acquire) <= i)
                break;
            if (time(NULL) - since > REC_GUARD_S) {
                fprintf(stderr, "fs_rec: no record for %d s after record %lld: fs_sim has ended without saying so\n",
                        REC_GUARD_S, (long long)i);
                return 1;
            }
            nanosleep(&one_ms, NULL);
        }
        if (w <= i) break;
        struct fs_truth r;
        if (fs_truth_read(truth, i, &r) != 0) {
            fprintf(stderr, "fs_rec: record %lld is not whole in the ring (written over before it was taken)\n",
                    (long long)i);
            return 1;
        }
        if (rec_take(&rc, &r) != 0) {
            rcode = 1;
            break;
        }
        i++;
        atomic_store_explicit(&ack->taken, i, memory_order_release);
    }
    if (rcode == 0 && rec_end(&rc) != 0) rcode = 1;
    if (fflush(stdout) != 0) rcode = 1;
    fprintf(stderr, "fs_rec: %lld records taken; %d scenes written, %d of them with a failure in their transcript%s\n",
            (long long)i, rc.scenes, rc.failed, rcode ? "; fs_rec FAILED" : "");
    return rcode;
}
