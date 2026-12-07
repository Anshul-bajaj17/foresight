/*
 * fs_sim's copy of an AI's timing (fs_sched.h, as fs_ai computes it): when the AI has work, and what it has
 * computed and not yet released. Moved here unchanged from src/sim/fs_sim.c, so that fs_rec's host check
 * (src/rec/rec_host.c, tests/host/test_rec_stream.sh) uses fs_sim's own code for the truth object's next release
 * (truth.h).
 */
#ifndef FS_AI_MIRROR_H
#define FS_AI_MIRROR_H

#include <string.h>

#include "fs_sched.h"

#define MAX_PEND 4

/* fs_sim's copy of an AI's timing: when it has work (fs_sched.h, as fs_ai computes it). A dead AI (killed
   and not yet back) has no work; its cycles before the restart time are not run; at its first cycle at or
   after it, revive says that fs_sim must first wait for the restarted AI. */
struct ai_mirror {
    double next_cycle;
    int npend, rel[MAX_PEND];
    int dead, revive;
    double t_restart;
    int released;                      /* step mode: the commands released in the tick of the last call */
};

static inline int ai_work(struct ai_mirror *a, int k)
{
    double t = fs_tick_time(k);
    int work = 0;
    a->released = 0;
    while (a->npend > 0 && a->rel[0] <= k) {
        memmove(&a->rel[0], &a->rel[1], sizeof a->rel[0] * (size_t)(a->npend - 1));
        a->npend--;
        a->released++;
        work = 1;
    }
    while (fs_cycle_due(t, a->next_cycle)) {
        if (a->dead && a->next_cycle < a->t_restart) {
            a->next_cycle += FS_P;
            continue;
        }
        if (a->dead) {
            a->dead = 0;
            a->revive = 1;
        }
        if (a->npend < MAX_PEND) a->rel[a->npend++] = fs_first_tick_release(a->next_cycle + FS_L);
        a->next_cycle += FS_P;
        work = 1;
    }
    return work;
}

#endif
