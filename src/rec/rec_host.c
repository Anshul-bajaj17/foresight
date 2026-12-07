/*
 * fs_rec_host: fs_rec's host check (decision 37; tests/host/test_rec_stream.sh). fs_rec's stream-making code (rec.c,
 * scene.c, feed.c) fed the truth of the host closed loop through a stand-in for what fs_sim and the loops write on
 * QNX, in their own code where it is shared:
 *  - the loop's object (/fs-v<k>-cmd) after each tick, filled with fs_loop.c tick()'s assignments from the host
 *    loop's state (fs_hold, fs_rule, fs_fore), field for field;
 *  - fs_sim's copy of the AI's timing (ai_mirror.h, fs_sim's own code), with fs_sim's kill (dead, nothing pending);
 *  - fs_sim's records (truth.h fs_truth_fill, as fs_sim.c's truth_record() makes them), written into a truth object's
 *    ring (fs_truth_write) and read back out of it (fs_truth_read) as fs_rec reads them, then rec_take().
 * What it cannot stand in for (fs_sim's and fs_loop's processes, the shared memory, the handshake) is checked on the
 * VM by scripts/record_scenes_qnx.sh, against the host build's stream bit for bit.
 *
 *   fs_rec_host SCENARIOS REFERENCE SCENE [--source host|qnx]
 *
 * SCENE: 1 to 5, or "all": the five scenes one after another in one process, as fs_rec takes them on QNX from one
 * batch, in the order fs_sim runs them (the scenario file's: scenes 5, 3, 2, 4, 1), as runs 1 to 5.
 *
 * The scene's stream goes to standard output and its transcript to standard error, as fs_scene's. It also checks
 * that each vehicle's outcome made from the records (scene.c, as run.c makes it) is the closed loop's own, field for
 * field, digest included. Exit 0; 1 if anything differs or a record is out of place; 2 on a usage or input error.
 * Simulated time only: nothing is timed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai_mirror.h"
#include "hold.h"
#include "rec.h"
#include "reflex.h"
#include "reflex_tick.h"
#include "rules.h"
#include "run.h"
#include "scenario.h"
#include "scene.h"
#include "truth.h"

static struct fs_truth_obj ring;       /* the truth object's ring */
static struct fs_cmd_rec cmdr;         /* the loop's command record of the vehicle being run (shm.h) */
static uint32_t cmd_adopted;           /* and its object's count of publications adopted (fs_cmd_obj.adopted) */
static int64_t nrec;

struct stand {
    int run, v, k_kill, err;
    const struct fs_scenario *s;
    struct ai_mirror mir;
    uint32_t adopted, rx_adopted;      /* fs_sim's counts of the loop's adoptions at the tick before */
    struct rec *rc;
};

/* fs_sim's record, through the ring as fs_rec reads it */
static void put(struct stand *st, const struct fs_truth *r)
{
    struct fs_truth got;
    fs_truth_write(&ring, nrec, r);
    if (fs_truth_read(&ring, nrec, &got) != 0 || memcmp(&got, r, sizeof got) != 0) {
        fprintf(stderr, "fs_rec_host: record %lld did not come out of the ring as it went in\n", (long long)nrec);
        st->err = 1;
    }
    nrec++;
    if (rec_take(st->rc, &got) != 0) st->err = 1;
}

static void stand_in(const struct fs_tick_view *view, void *ctx)
{
    struct stand *st = ctx;
    int v = st->v;
    struct fs_cmd_rec *c = &cmdr;
    if (!view->final) {
        /* fs_sim's step loop at tick k: the kill (before the AIs' work of the tick), then each AI's work */
        if (view->k == st->k_kill) {
            st->mir.dead = 1;
            st->mir.npend = 0;
        }
        (void)ai_work(&st->mir, view->k);
        /* the loop's object after its tick, as fs_loop.c's tick() writes it */
        c->run = st->run;
        c->tick = view->k;
        c->u[0] = view->u[0];
        c->u[1] = view->u[1];
        c->held = view->hold->meas;
        c->has_held = view->hold->has_meas;
        c->last_out_t = view->hold->last_out_t;
        c->braking = (v == 1 || v == 2) && view->rule->has_trig;
        c->has_trig = (v == 1 || v == 2) && view->rule->has_first_trig;
        c->first_trig = view->rule ? view->rule->first_trig : 0.0;   /* fs_loop's rule is zero for v 0 and 3 */
        c->hold_cmd[0] = view->hold->cmd[0];
        c->hold_cmd[1] = view->hold->cmd[1];
        cmd_adopted += (uint32_t)view->ncmd;
        if (v == 3) {
            const struct fs_reflex *R = view->loop->R;
            c->mode = view->mode;
            c->rx_adopted += (uint32_t)view->nreflex;
            c->rx_t_obs = R ? R->t_obs : -1.0;
            c->rx_model = R ? R->has_model : -1;
        }
    }
    /* fs_sim's record: the world before the tick's step (the view's), or after the last step (final) */
    struct fs_truth r;
    fs_truth_fill(&r, st->run, st->s, 4, v, view->k, view->final, view->w, c, cmd_adopted, &st->adopted, &st->rx_adopted,
                  st->mir.npend, st->mir.npend > 0 ? st->mir.rel[0] : 0);
    put(st, &r);
}

static int same_outcome(const struct fs_outcome *a, const struct fs_outcome *b)
{
    return a->end == b->end && a->t_end == b->t_end && a->impact == b->impact && a->hard_ms == b->hard_ms &&
           a->brake3_ms == b->brake3_ms && a->has_trig == b->has_trig && a->trig == b->trig && a->v_end == b->v_end &&
           a->n == b->n && a->digest == b->digest;
}

int main(int argc, char **argv)
{
    char err[256];
    int source = SC_SRC_HOST, list[5] = {0}, nlist = 1;
    static const int FS_SIM_ORDER[5] = {5, 3, 2, 4, 1};   /* the scenes in tests/data/scenarios-equiv.txt's order */
    if (argc >= 4 && strcmp(argv[3], "all") == 0) {
        memcpy(list, FS_SIM_ORDER, sizeof list);
        nlist = 5;
    } else if (argc < 4 || (list[0] = atoi(argv[3])) < 1 || list[0] > 5) {
        fprintf(stderr, "usage: fs_rec_host SCENARIOS REFERENCE SCENE(1-5|all) [--source host|qnx]\n");
        return 2;
    }
    for (int a = 4; a < argc; a++) {
        if (strcmp(argv[a], "--source") == 0 && a + 1 < argc && strcmp(argv[a + 1], "host") == 0) {
            source = SC_SRC_HOST;
            a++;
        } else if (strcmp(argv[a], "--source") == 0 && a + 1 < argc && strcmp(argv[a + 1], "qnx") == 0) {
            source = SC_SRC_QNX;
            a++;
        } else {
            fprintf(stderr, "fs_rec_host: unknown argument %s\n", argv[a]);
            return 2;
        }
    }
    struct rec rc = {argv[1], argv[2], stdout, source, 0, 0, 0, 0};
    ring.magic = FS_TRUTH_MAGIC;
    ring.version = FS_OBJ_VERSION;
    int bad = 0;
    for (int j = 0; j < nlist; j++) {
        static struct fs_scenario scn;
        const char *cls;
        long seed;
        scene_def(list[j], &cls, &seed);
        int r = fs_scenario_find(argv[1], cls, seed, &scn, err, sizeof err);
        if (r != 1) {
            fprintf(stderr, "fs_rec_host: %s %ld: %s\n", cls, seed, r == 0 ? "not in the scenarios" : err);
            return 2;
        }
        struct fs_outcome loop_out[4];
        for (int v = 0; v < 4; v++) {
            struct stand st;
            memset(&st, 0, sizeof st);
            memset(&cmdr, 0, sizeof cmdr);
            cmd_adopted = 0;
            st.run = j + 1;
            st.v = v;
            st.s = &scn;
            st.rc = &rc;
            st.k_kill = scn.has_kill ? fs_first_tick_at(scn.t_kill) : -1;
            st.mir.next_cycle = scn.phase;
            st.mir.t_restart = scn.t_restart;
            if (fs_run_observe(&scn, v, &loop_out[v], NULL, NULL, stand_in, &st) != 0 || st.err) {
                fprintf(stderr, "fs_rec_host: the run of %s failed, or its records\n", FS_VEHICLE_NAMES[v]);
                return 1;
            }
            /* the scene's state holds this vehicle's outcome until the next run's first record */
            if (!same_outcome(&loop_out[v], scene_out(v))) {
                fprintf(stderr, "fs_rec_host: scene %d, %s: the outcome made from the records is not the closed loop's\n",
                        list[j], FS_VEHICLE_NAMES[v]);
                bad = 1;
            }
        }
    }
    if (rc.scenes != nlist) {
        fprintf(stderr, "fs_rec_host: %d scenes written, %d expected\n", rc.scenes, nlist);
        return 1;
    }
    fprintf(stderr, "  fs_rec_host: %lld records through the ring; each vehicle's outcome from its records %s\n",
            (long long)nrec, bad ? "DIFFERS from the closed loop's" : "is the closed loop's, digest included");
    return rec_end(&rc) != 0 || bad ? 1 : 0;
}
