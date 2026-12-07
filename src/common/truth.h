/*
 * The truth object (PLAN.md 2.2, decision 37): what the viewer's stream (viewer/DESIGN.md 3) needs of a run on QNX
 * that the other objects do not carry, for fs_rec, so that the viewer replays runs made on QNX. Written only by
 * fs_sim, in step mode, with -T (recording); read only by fs_rec.
 *
 *   /fs-truth   fs_sim   one record per vehicle and tick: the vehicle's world before the tick's step (its pose,
 *                        speed and hazards, the oncoming car, when its sensors first showed the hazard (t_det,
 *                        t_zone, t_onset), how it ended), the command applied at the tick, the loop's state after
 *                        the tick as the loop's object says it (the held command, when it was adopted, the brake
 *                        rule braking, foresight's mode and its reflex in use) and fs_sim's copy of the AI's timing
 *                        (the release tick of the next output); and once per vehicle and run a final record, the
 *                        world after its last step. The records are what fs_scene's observer is shown of a run on
 *                        the host (run.h, fs_tick_view), so that fs_rec's stream equals fs_scene's byte for byte
 *                        (tests/host/test_rec_stream.sh; scripts/record_scenes_qnx.sh on the VM).
 *   /fs-rec     fs_rec   how many records fs_rec has taken: fs_sim writes record i over record i - FS_TRUTH_RING
 *                        only once fs_rec has taken that one, so fs_rec misses none.
 *
 * Who may open them: fs_sim makes both as root, before it gives up root (fs_shm_create_owned), owned by fs_sim's
 * user (981) and fs_rec's group (984): /fs-truth mode 0640 (fs_sim writes, fs_rec reads), /fs-rec mode 0660 (fs_rec
 * writes, fs_sim reads). The loops (982), the AIs and fs_fault (983) are neither the owner nor in the group, and are
 * not to open either; S8 checks it on the target. The security policy (image/fs.secpol) names no shared object.
 *
 * Nothing waits on fs_rec unless fs_sim records (-T): then, when the ring is full, fs_sim waits under its guard
 * (60 s) for fs_rec to take the oldest record. The wait is between two ticks, after the commands of the tick are
 * read and before the worlds step, and changes no value of the run: fs_sim writes more, and computes nothing
 * differently (E3 and E4 run without -T, exactly as before).
 */
#ifndef FS_TRUTH_H
#define FS_TRUTH_H

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "shm.h"
#include "world.h"

#define FS_TRUTH_MAGIC 0x46535452u     /* "FSTR" */
#define FS_RECACK_MAGIC 0x46535243u    /* "FSRC" */
#define FS_TRUTH_RING 1024             /* records in the ring: 256 ticks of four vehicles */
#define FS_TRUTH_NAME "/fs-truth"
#define FS_RECACK_NAME "/fs-rec"
#define FS_TRUTH_MODE 0640
#define FS_RECACK_MODE 0660

/* One vehicle at one tick (final 0), or after its run's last step (final 1, tick = the ticks run) */
struct fs_truth {
    int32_t run, vehicle, tick, final;
    char cls[16];                      /* the run's scenario */
    int64_t seed;
    int32_t n_ticks, nactive;          /* its ticks; the vehicles in the run */
    double t;                          /* the tick's time (k * DT); on the final record, the world's time */
    /* the world: before the tick's step; on the final record, after the last step */
    double x[NX];
    double front;                      /* fs_world_front() */
    int32_t nobjs, obj_started, obj_appear, has_onc;
    double obj_x, obj_y, obj_speed, onc_front;   /* object 0 (the hazard), the oncoming car's front */
    int32_t end, has_t_det, has_t_zone, has_t_onset;
    double end_t, end_impact, t_det, t_zone, t_onset, min_clear;
    /* the command applied at the tick; on the final record, the last one applied */
    double u[2];
    /* the loop's state after the tick, from its object (/fs-v<k>-cmd), as fs_sim read it for the step */
    double hold_cmd[2];                /* the held command (fs_hold.cmd) */
    double cmd_obs_t;                  /* its observation's time; -1.0 before the first (fs_hold.cmd_obs_t) */
    double last_out_t;                 /* when the last command was adopted (fs_hold.last_out_t) */
    double first_trig;                 /* a brake rule's first trigger (has_first_trig) */
    double rx_t_obs;                   /* foresight: the reflex in use's observation time; -1.0 if none */
    int32_t mode;                      /* foresight's mode (FS_MODE_*); -1 for the other vehicles */
    int32_t braking;                   /* a brake rule brakes (fs_rule.has_trig) */
    int32_t has_first_trig;
    int32_t rx_model;                  /* foresight: the reflex in use has a fit (1) or not (0); -1 if none */
    int32_t ncmd, nreflex;             /* commands and reflexes adopted in the tick */
    /* fs_sim's copy of the AI's timing (ai_mirror.h) after the tick: an output computed and not yet released, and
       the release tick of the first */
    int32_t has_next, next_rel_tick;
};

/* an entry's record */
struct fs_truth_rec {
    int64_t index;                     /* the record's number in the batch, from 0 */
    struct fs_truth r;
};

struct fs_truth_ent {
    _Atomic uint64_t seq;              /* odd while fs_sim writes the entry */
    _Atomic uint64_t w[FS_WORDS(struct fs_truth_rec)];   /* struct fs_truth_rec, as words (seqword.h, PLAN.md
                                                            decision 68) */
};

struct fs_truth_obj {
    uint32_t magic, version;
    _Atomic int32_t recording;         /* fs_sim records (-T) */
    _Atomic int32_t over;              /* fs_sim has written the batch's last record */
    _Atomic int64_t written;           /* records written in the batch; record i is in e[i % FS_TRUTH_RING] */
    struct fs_truth_ent e[FS_TRUTH_RING];
};

struct fs_recack_obj {
    uint32_t magic, version;
    _Atomic int32_t ready;             /* fs_rec has both objects */
    _Atomic int64_t taken;             /* records fs_rec has taken: fs_sim may write record i once taken > i - RING */
};

/* The world part of a record: the vehicle's world (before the tick's step, or after the last) */
static inline void fs_truth_world(struct fs_truth *r, const struct fs_world *w)
{
    memcpy(r->x, w->x, sizeof r->x);
    r->front = fs_world_front(w);
    r->nobjs = w->nobjs;
    if (w->nobjs > 0) {
        const struct fs_obj *ob = &w->objs[0];
        r->obj_started = ob->started;
        r->obj_appear = ob->spec.appear;
        r->obj_x = ob->x;
        r->obj_y = ob->y;
        r->obj_speed = ob->speed;
    }
    r->has_onc = w->has_onc;
    r->onc_front = w->onc_front;
    r->end = w->end;
    r->end_t = w->end_t;
    r->end_impact = w->end_impact;
    r->has_t_det = w->has_t_det;
    r->t_det = w->t_det;
    r->has_t_zone = w->has_t_zone;
    r->t_zone = w->t_zone;
    r->has_t_onset = w->has_t_onset;
    r->t_onset = w->t_onset;
    r->min_clear = w->min_clear;
}

/* The loop's part of a record, from vehicle v's loop object after the tick (fs_loop.c's tick() writes it): c its
   record (a copy), c_adopted its count of commands adopted. *adopted and *rx_adopted are the object's counts at the
   tick before (0 at the run's start): the adoptions of this tick are the difference, and they are set to the counts
   now. */
static inline void fs_truth_loop(struct fs_truth *r, int v, const struct fs_cmd_rec *c, uint32_t c_adopted,
                                 uint32_t *adopted, uint32_t *rx_adopted)
{
    r->u[0] = c->u[0];
    r->u[1] = c->u[1];
    r->hold_cmd[0] = c->hold_cmd[0];
    r->hold_cmd[1] = c->hold_cmd[1];
    r->cmd_obs_t = c->has_held ? c->held.t_obs : -1.0;   /* fs_hold_adopt() sets both; fs_hold_init() -1.0 */
    r->last_out_t = c->last_out_t;
    r->braking = c->braking;
    r->has_first_trig = c->has_trig;
    r->first_trig = c->first_trig;
    r->mode = v == 3 ? c->mode : -1;
    r->rx_t_obs = v == 3 ? c->rx_t_obs : -1.0;
    r->rx_model = v == 3 ? c->rx_model : -1;
    r->ncmd = (int32_t)(c_adopted - *adopted);
    r->nreflex = v == 3 ? (int32_t)(c->rx_adopted - *rx_adopted) : 0;
    *adopted = c_adopted;
    *rx_adopted = c->rx_adopted;
}

/* A whole record: vehicle v of run run_no (scenario s, nactive vehicles) at tick k, or its final record (final 1, k
   the ticks run); w its world, c and c_adopted its loop's record and count of commands adopted after the tick (on
   the final record, after the run's last tick), *adopted and *rx_adopted as for fs_truth_loop, m_npend and m_rel0 fs_sim's copy of the AI's timing after the tick
   (ai_mirror.h: npend, rel[0]) */
static inline void fs_truth_fill(struct fs_truth *r, int run_no, const struct fs_scenario *s, int nactive, int v,
                                 int k, int final, const struct fs_world *w, const struct fs_cmd_rec *c,
                                 uint32_t c_adopted, uint32_t *adopted, uint32_t *rx_adopted, int m_npend, int m_rel0)
{
    memset(r, 0, sizeof *r);
    r->run = run_no;
    r->vehicle = v;
    r->tick = k;
    r->final = final;
    memcpy(r->cls, s->cls, sizeof r->cls);
    r->seed = s->seed;
    r->n_ticks = s->n_ticks;
    r->nactive = nactive;
    r->t = final ? w->t : (double)k * FS_DT;
    fs_truth_world(r, w);
    fs_truth_loop(r, v, c, c_adopted, adopted, rx_adopted);
    r->has_next = m_npend > 0;
    r->next_rel_tick = m_npend > 0 ? m_rel0 : 0;
}

/* Writes record index into the ring (the caller has made sure that the record it replaces has been taken) */
static inline void fs_truth_write(struct fs_truth_obj *o, int64_t index, const struct fs_truth *r)
{
    struct fs_truth_ent *e = &o->e[index % FS_TRUTH_RING];
    uint64_t s = atomic_load_explicit(&e->seq, memory_order_relaxed);
    atomic_store_explicit(&e->seq, s + 1u + (s & 1u), memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    struct fs_truth_rec tr;
    memset(&tr, 0, sizeof tr);
    tr.index = index;
    tr.r = *r;
    fs_words_store(e->w, &tr, sizeof tr);
    atomic_store_explicit(&e->seq, s + 2u + (s & 1u), memory_order_release);
    atomic_store_explicit(&o->written, index + 1, memory_order_release);
}

/* Copies record index out of the ring: 0, or -1 if it is not there whole (being written, or another record) */
static inline int fs_truth_read(const struct fs_truth_obj *o, int64_t index, struct fs_truth *r)
{
    const struct fs_truth_ent *e = &o->e[index % FS_TRUTH_RING];
    uint64_t s0 = atomic_load_explicit(&e->seq, memory_order_acquire);
    struct fs_truth_rec tr;
    fs_words_load(&tr, e->w, sizeof tr);
    atomic_thread_fence(memory_order_acquire);
    if ((s0 & 1u) || atomic_load_explicit(&e->seq, memory_order_relaxed) != s0 || tr.index != index) return -1;
    *r = tr.r;
    return 0;
}

#endif
