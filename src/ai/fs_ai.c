/*
 * fs_ai: one vehicle's AI (PLAN.md 2.1). It reads the observation of its cycle tick, computes, and
 * publishes in its own shared object at the release tick, the observation's time plus L (fs_sched.h). It
 * connects to no channel: everything it says goes through its object.
 *
 * Step mode (PLAN.md 2.4): on fs_sim's pulse for tick k it publishes what is released in tick k, runs the
 * cycles due in tick k, and then says in its object that it is done with tick k. The AIs of the AI alone
 * and of the two brake rules run the network alone: one evaluation per cycle, the command (decision 7).
 *
 * Real-time mode (PLAN.md 2.3; the run object's mode, fs_sim -R): the AI has its own timer, a pulse to its own
 * channel, armed for T0 + its next work tick (its slot: the loop's tick k - 1 and fs_sim's tick k are armed for the
 * same time), the work tick being the next release or cycle tick, in the same order: what is released in the tick
 * is published, then the cycle due in it is run. Nobody is waited for. The times it armed are recorded
 * (rt_slot_lo_ns, rt_slot_hi_ns). The AI's main thread (its timer, its publications, its schedule) is placed on
 * the run's CPU (/fs-run rt_cpu) with fs_sim and the loops, at a priority below both, so that in its slot it is
 * meant to come after the loop's command and fs_sim's frame; it records the CPUs it ran on (rt_cpus). Foresight's fit is meant to run on threads free on every CPU (decision 33): a fit thread of its own, made
 * before the main thread is placed, calls fs_fit_reflex(), whose worker threads were made at the start; the main
 * thread hands each cycle's fit to it and names the reflex at its release tick once the fit is done (if it is not
 * done by then, the reflex is published late, at the first slot after, and the loop counts that, M4). The cycle
 * reads the observation of its tick from the observation ring and foresight's held command of the tick before
 * from the loop's ring (shm.h): a late cycle computes what it would have computed on time. If either is not
 * written yet in the cycle's slot (the AI ran before fs_sim or the loop), that is counted (rt_wait_obs,
 * rt_wait_hold; information) and the cycle is tried again at the next slot; if the observation is gone (overwritten), the
 * cycle is not run and counted (rt_missed_cycles); if the loop never wrote the held command of the tick before
 * (it skipped that tick), the newest one before it is used and that is counted (rt_stale). The run of its vehicle
 * ends when fs_sim says so (the run object's v_end and ended): the AI then stops.
 *
 * Foresight's AI (vehicle 3) also fits the reflex at each cycle (fs_fit_reflex: the drive, the thresholds,
 * the futures, the fit; on worker threads, decision 13) and hands it over in the three slots of its object
 * (handover.h, PLAN.md 3): it fits in its own memory (ho_w), copies the reflex into a slot the header does not
 * name (fs_ho_end, as atomic words: PLAN.md decision 68), and names it in the header at the release tick, never
 * before. As the reference's Foresight3.cycle, the cycle's
 * schedule is the held command (the loop's, after the tick before) and the commands computed but not yet
 * adopted by the loop: those released in this tick (taken before anything is published) and, last, the
 * command this cycle has just computed (Driver.cycle appends it to the pending outputs before
 * Foresight3.cycle builds the schedule).
 *
 * The command is published under a sequence word (the object's pub_seq) and carries its own number, so that a
 * loop that reads it while the AI publishes the next one (real-time mode) never takes a mixture of the two.
 *
 * The AI's death and restart (PLAN.md 4.2, 4.3, decision 19): fs_fault kills the AIs at the scenario's kill
 * time (in step mode between two ticks, when fs_sim asks it; in real-time mode on its own timer, 100 us before
 * the AIs' slot of the kill's tick: fs_fault.c); what they had computed and not published is lost. fs_slm is
 * configured to start each again. A restarted AI finds its own object still there (its loop maps it and keeps doing
 * so): it maps it again rather than making a new one, goes on from the publication numbers in it, and resumes
 * the cycle grid at its first point at or after the scenario's restart time (the grid accumulated from the
 * phase, as the reference's next_cycle). Its schedule then holds the held command alone, as the reference's
 * after a kill. It says it is back (the object's back = the run) once its channel is attached; in real-time
 * mode it first arms its timer for its first cycle (if it is up only after that cycle's tick, the pulse is expected at
 * once, and a publication that misses its release tick is late and counted).
 *
 * Each process says on standard error that it started, as soon as it has read its arguments ("fs_ai K: started
 * (pid P)"), and, when fs_sim's exit pulse ends it, that the batch is over ("fs_ai K: ends: the batch is over"),
 * each line in a single write (say_line), so that the lines of the AIs, which share a log, are meant never to be mixed.
 * S6 counts an AI's processes by these lines (C1B-SIM-2), so that one that ends before it reaches its object,
 * which the object's count of incarnations never sees, is counted too.
 *
 *   fs_ai -v K [-t THREADS]          (K: the vehicle, 0 to 3; THREADS: foresight's workers, default 4)
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "foresee.h"
#include "fs_sched.h"
#include "ipc.h"
#include "net.h"
#include "privilege.h"
#include "shm.h"

#define MAX_PEND 4
/* real-time mode: the AI's slot of tick k at T0 + k ms (PLAN.md 2.3), with fs_sim's tick k and the loop's k - 1 */
#define AI_SLOT_NS 0

static int die(const char *what)
{
    fprintf(stderr, "fs_ai: %s: %s\n", what, strerror(errno));
    return 1;
}

/* foresight: a reflex fitted and written into its slot, not yet named in the header */
struct rx_pend {
    int has, slot, release_tick;
    uint64_t pubno;
};

/* The AI's state, shared by step and real-time mode */
static int v = -1, fore;

/* "fs_ai K: <text>" on standard error in a single write: the AIs' processes write into the same log (fs_slm's), at
   times all at once (fs_sim's exit pulse), and S6 reads their lines, which must therefore never be mixed */
static void say_line(const char *text)
{
    char line[128];
    int n = snprintf(line, sizeof line, "fs_ai %d: %s\n", v, text);
    if (n > 0 && (size_t)n < sizeof line) {
        ssize_t w = write(STDERR_FILENO, line, (size_t)n);
        (void)w;
    }
}
static struct fs_foresee *F;
static const struct fs_run_obj *run;
static const struct fs_obs_obj *obs;
static struct fs_ai_obj *me;
static const struct fs_cmd_obj *loop;  /* foresight: its loop's object, for the held command */
static int run_no, npend;
static uint64_t pubno, rx_pubno;
static double next_cycle;
static struct fs_ai_pub pend[MAX_PEND];
static double pend_trel[MAX_PEND];     /* each pending command's release time, next_cycle + L, as computed */
static struct rx_pend rxp;
static struct fs_ho_writer ho_w;       /* foresight: the reflex's own memory before it goes into the slot */

/* Publishes what is released in tick k, and never before: the commands, then the reflex. ns: when (real-time
   mode, M2), 0 in step mode. Each command goes under the publication's sequence word, with its number. */
static void publish_due(int k, int64_t ns)
{
    while (npend > 0 && pend[0].release_tick <= k) {
        struct fs_ai_pub p = pend[0];
        p.pubno = pubno + 1u;
        p.pub_ns = ns;
        uint64_t q = atomic_load_explicit(&me->pub_seq, memory_order_relaxed);
        uint64_t odd = q + 1u + (q & 1u);
        atomic_store_explicit(&me->pub_seq, odd, memory_order_relaxed);
        atomic_thread_fence(memory_order_release);
        fs_words_store(me->pub, &p, sizeof p);
        atomic_store_explicit(&me->pub_seq, odd + 1u, memory_order_release);
        atomic_store_explicit(&me->pubno, ++pubno, memory_order_release);
        memmove(&pend[0], &pend[1], sizeof pend[0] * (size_t)(npend - 1));
        memmove(&pend_trel[0], &pend_trel[1], sizeof pend_trel[0] * (size_t)(npend - 1));
        npend--;
    }
    if (fore && rxp.has && rxp.release_tick <= k) {
        me->rx_pub_ns = ns;
        me->rx_pub_no = rxp.pubno;
        fs_ho_publish(&me->ho, rxp.slot, rxp.pubno);
        me->rx_published++;
        rxp.has = 0;
    }
}

/* foresight: the cycle's schedule, before anything of its tick is published (Foresight3.cycle:
   sched = [(0.0, self.cmd)] + [(ta - t, u) for the commands pending]); the held command hc */
static void sched_begin(struct fs_cycle_in *in, const double hc[2])
{
    memset(in, 0, sizeof *in);
    in->sched[0].tau = 0.0;
    in->sched[0].u[0] = hc[0];
    in->sched[0].u[1] = hc[1];
    in->nsched = 1;
    for (int i = 0; i < npend && in->nsched < FS_MAX_SCHED; i++) {
        in->sched[in->nsched].tau = pend_trel[i] - next_cycle;
        in->sched[in->nsched].u[0] = pend[i].cmd.u[0];
        in->sched[in->nsched].u[1] = pend[i].cmd.u[1];
        in->nsched++;
    }
}

/* One cycle at next_cycle on the observation m: the network, the command pending until its release tick;
   foresight's reflex, fitted in the AI's own memory and copied into a slot the header does not name (in: its
   schedule, begun by sched_begin).
   0, or -1: the AI ends. */
static int cycle(const struct fs_meas *m, struct fs_cycle_in *in)
{
    if (npend == MAX_PEND) {
        fprintf(stderr, "fs_ai %d: too many outputs pending\n", v);
        return -1;
    }
    pend_trel[npend] = next_cycle + FS_L;
    struct fs_ai_pub *p = &pend[npend++];
    fs_net(m->obs, p->cmd.u);
    p->cmd.t_obs = next_cycle;
    p->cmd.kappa = m->obs[O_KAPPA];
    p->cmd.mu = m->obs[O_MU];
    p->cmd.epsi = m->obs[O_EPSI];
    p->cmd.ey = m->obs[O_EY];
    p->release_tick = fs_first_tick_release(next_cycle + FS_L);
    if (fore) {
        /* R = fit_reflex(...), in the AI's own memory; fs_ho_end copies it into a slot the header does not name */
        if (rxp.has) {
            fprintf(stderr, "fs_ai %d: a reflex still pending at a new cycle\n", v);
            return -1;
        }
        /* the command just computed, released at next_cycle + L, ends the schedule */
        if (in->nsched < FS_MAX_SCHED) {
            in->sched[in->nsched].tau = pend_trel[npend - 1] - next_cycle;
            in->sched[in->nsched].u[0] = p->cmd.u[0];
            in->sched[in->nsched].u[1] = p->cmd.u[1];
            in->nsched++;
        }
        in->t_obs = next_cycle;
        memcpy(in->o0, m->obs, sizeof in->o0);
        in->s_abs = m->s;
        in->has_ay = 1;
        in->ay_meas = m->ay;
        in->stall_slots = fs_stall_slots(run->has_kill);
        in->nboxes = run->nboxes;
        in->boxes = (const double (*)[4])run->boxes;
        int slot = fs_ho_next_slot(&me->ho, 0);
        struct fs_reflex *R = fs_ho_begin(&me->ho, &ho_w, slot);
        memset(R, 0, sizeof *R);
        if (fs_fit_reflex(F, in, R) != 0) {
            fprintf(stderr, "fs_ai %d: fit_reflex failed at t %.3f\n", v, next_cycle);
            return -1;
        }
        rxp.has = 1;
        rxp.slot = slot;
        rxp.pubno = ++rx_pubno;
        rxp.release_tick = fs_first_tick_release(next_cycle + FS_LF);
        fs_ho_end(&me->ho, &ho_w, slot, rxp.pubno, rxp.release_tick);
    }
    me->cycles++;
    next_cycle += FS_P;
    return 0;
}

/* ---- real-time mode (PLAN.md 2.3) ---- */

static struct fs_server srv;
static struct fs_rt_timer tm = {.self = -1};
static int rt;                         /* the run is in real-time mode */
static int64_t epoch_ns;
static int k_arm = -1;                 /* the work tick the timer is armed for; -1: none */
static int cyc_wait;                   /* the cycle of tick k_arm waits for its observation or held command */
static int rx_wait;                    /* foresight: the reflex released at tick k_arm waits for its fit */
static int cyc_seen_obs, cyc_seen_hold; /* that cycle's waits, each counted once */
static struct fs_cycle_in rt_in;       /* foresight: that cycle's schedule, begun before the tick's publications */
static int pinned = -1;                /* the CPU the main thread runs on (its run mask), -1 none */

/* foresight's fit thread (real-time mode): it runs fs_fit_reflex() on the job the main thread hands it, completes
   the slot (fs_ho_end) and says it is done; the main thread names the slot at the release tick */
static pthread_t fit_th;
static int fit_made, fit_free;         /* made; made while the main thread was not placed (so it is meant not to be) */
static pthread_mutex_t fit_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t fit_go = PTHREAD_COND_INITIALIZER;
static unsigned fit_req;               /* jobs handed over (under fit_mu) */
static _Atomic unsigned fit_fin;       /* the last job done */
static int fit_rc;                     /* its result */
static struct fs_cycle_in fit_in;
static struct fs_reflex *fit_R;
static int fit_slot, fit_release;
static uint64_t fit_pubno;

static void *fit_main(void *arg)
{
    unsigned seen = 0;
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&fit_mu);
        while (fit_req == seen) pthread_cond_wait(&fit_go, &fit_mu);
        seen = fit_req;
        pthread_mutex_unlock(&fit_mu);
        me->rt_fit_cpus |= fs_cpu_bit();
        int rc = fs_fit_reflex(F, &fit_in, fit_R);
        if (rc == 0) fs_ho_end(&me->ho, &ho_w, fit_slot, fit_pubno, fit_release);
        me->rt_fit_cpus |= fs_cpu_bit();
        fit_rc = rc;
        atomic_store_explicit(&fit_fin, seen, memory_order_release);
    }
    return NULL;
}

/* the last fit handed over is done (or none was) */
static int fit_idle(void)
{
    pthread_mutex_lock(&fit_mu);
    unsigned req = fit_req;
    pthread_mutex_unlock(&fit_mu);
    return atomic_load_explicit(&fit_fin, memory_order_acquire) == req;
}

/* Real-time mode, once per process: foresight's fit thread (made first, with the main thread's priority, never
   placed), then the main thread on the run's CPU (PLAN.md 2.1). 0, or -1. */
static int rt_place(void)
{
    if (fore && !fit_made) {
        pthread_attr_t at;
        int rc = pthread_attr_init(&at);
        if (rc == 0) rc = pthread_attr_setinheritsched(&at, PTHREAD_INHERIT_SCHED);
        if (rc == 0) rc = pthread_create(&fit_th, &at, fit_main, NULL);
        if (rc != 0) {
            fprintf(stderr, "fs_ai %d: the fit thread: %s\n", v, strerror(rc));
            return -1;
        }
        pthread_attr_destroy(&at);
        fit_made = 1;
        fit_free = pinned < 0;
    }
    if (pinned != run->rt_cpu) {
        if (fs_run_on_cpu(run->rt_cpu) != 0) {
            fprintf(stderr, "fs_ai %d: run mask (CPU %d): %s\n", v, run->rt_cpu, strerror(errno));
            return -1;
        }
        pinned = run->rt_cpu;
    }
    me->rt_pin = pinned;
    me->rt_fit_free = fore ? fit_free : 0;
    return 0;
}

/* the next tick with work: a release, or the next cycle's tick */
static int next_work_tick(void)
{
    int w = fs_first_tick_cycle(next_cycle);
    if (npend > 0 && pend[0].release_tick < w) w = pend[0].release_tick;
    if (fore && rxp.has && rxp.release_tick < w) w = rxp.release_tick;
    return w;
}

/* the timer at the AI's slot of tick j, the time armed recorded from the start of tick j (PLAN.md 2.3) */
static int rt_arm_at(int64_t j)
{
    int64_t when_ns = epoch_ns + j * 1000000 + AI_SLOT_NS, off_ns = when_ns - (epoch_ns + j * 1000000);
    if (off_ns < me->rt_slot_lo_ns) me->rt_slot_lo_ns = off_ns;
    if (off_ns > me->rt_slot_hi_ns) me->rt_slot_hi_ns = off_ns;
    return fs_rt_timer_arm(&tm, when_ns, 0);
}

/* the timer at the AI's slot of tick k (k_arm = k) */
static int rt_arm(int k)
{
    k_arm = k;
    return rt_arm_at(k);
}

/* the timer at the first slot of a tick that is still to come (work that waits; k_arm stays) */
static int rt_arm_retry(void)
{
    int64_t j = (fs_now_ns() - epoch_ns - AI_SLOT_NS) / 1000000 + 1;
    if (j < 0) j = 0;
    return rt_arm_at(j);
}

static void rt_stop(void)
{
    k_arm = -1;
    cyc_wait = 0;
    rx_wait = 0;
    if (tm.has) fs_rt_timer_arm(&tm, 0, 0);
}

/* A new run (or the run a restarted AI rejoins) in real-time mode: placed, a timer for it, armed for the first
   work tick. 0, or -1. */
static int rt_begin(void)
{
    rt = 1;
    epoch_ns = run->epoch_ns;
    cyc_wait = 0;
    rx_wait = 0;
    if (rt_place() != 0) return -1;
    if (fs_rt_timer_new(&tm, &srv, FS_PRIO_AI, run_no) == -1) return -1;
    return rt_arm(next_work_tick());
}

/* Real-time mode: the commands released in tick k, as publish_due() publishes them (the reflex is published by
   rt_publish_rx(), once its fit is done). ns: when (M2). */
static void rt_publish_cmds(int k, int64_t ns)
{
    while (npend > 0 && pend[0].release_tick <= k) {
        struct fs_ai_pub p = pend[0];
        p.pubno = pubno + 1u;
        p.pub_ns = ns;
        uint64_t q = atomic_load_explicit(&me->pub_seq, memory_order_relaxed);
        uint64_t odd = q + 1u + (q & 1u);
        atomic_store_explicit(&me->pub_seq, odd, memory_order_relaxed);
        atomic_thread_fence(memory_order_release);
        fs_words_store(me->pub, &p, sizeof p);
        atomic_store_explicit(&me->pub_seq, odd + 1u, memory_order_release);
        atomic_store_explicit(&me->pubno, ++pubno, memory_order_release);
        memmove(&pend[0], &pend[1], sizeof pend[0] * (size_t)(npend - 1));
        memmove(&pend_trel[0], &pend_trel[1], sizeof pend_trel[0] * (size_t)(npend - 1));
        npend--;
    }
}

/* Real-time mode, foresight: names the pending reflex, its fit done (as publish_due() does) */
static void rt_publish_rx(int64_t ns)
{
    me->rx_pub_ns = ns;
    me->rx_pub_no = rxp.pubno;
    fs_ho_publish(&me->ho, rxp.slot, rxp.pubno);
    me->rx_published++;
    rxp.has = 0;
}

/* Real-time mode, foresight: the cycle as cycle() computes it, the fit handed to the fit thread (fit_main) instead
   of run here. 0, or -1: the AI ends. */
static int rt_cycle_fore(const struct fs_meas *m, struct fs_cycle_in *in)
{
    if (npend == MAX_PEND) {
        fprintf(stderr, "fs_ai %d: too many outputs pending\n", v);
        return -1;
    }
    pend_trel[npend] = next_cycle + FS_L;
    struct fs_ai_pub *p = &pend[npend++];
    fs_net(m->obs, p->cmd.u);
    p->cmd.t_obs = next_cycle;
    p->cmd.kappa = m->obs[O_KAPPA];
    p->cmd.mu = m->obs[O_MU];
    p->cmd.epsi = m->obs[O_EPSI];
    p->cmd.ey = m->obs[O_EY];
    p->release_tick = fs_first_tick_release(next_cycle + FS_L);
    if (rxp.has || !fit_idle()) {
        fprintf(stderr, "fs_ai %d: a reflex still pending at a new cycle\n", v);
        return -1;
    }
    /* the command just computed, released at next_cycle + L, ends the schedule */
    if (in->nsched < FS_MAX_SCHED) {
        in->sched[in->nsched].tau = pend_trel[npend - 1] - next_cycle;
        in->sched[in->nsched].u[0] = p->cmd.u[0];
        in->sched[in->nsched].u[1] = p->cmd.u[1];
        in->nsched++;
    }
    in->t_obs = next_cycle;
    memcpy(in->o0, m->obs, sizeof in->o0);
    in->s_abs = m->s;
    in->has_ay = 1;
    in->ay_meas = m->ay;
    in->stall_slots = fs_stall_slots(run->has_kill);
    in->nboxes = run->nboxes;
    in->boxes = (const double (*)[4])run->boxes;
    int slot = fs_ho_next_slot(&me->ho, 0);
    struct fs_reflex *R = fs_ho_begin(&me->ho, &ho_w, slot);
    memset(R, 0, sizeof *R);
    rxp.has = 1;
    rxp.slot = slot;
    rxp.pubno = ++rx_pubno;
    rxp.release_tick = fs_first_tick_release(next_cycle + FS_LF);
    /* the fit, on the fit thread: its own copy of the cycle's input */
    fit_in = *in;
    fit_R = R;
    fit_slot = slot;
    fit_pubno = rxp.pubno;
    fit_release = rxp.release_tick;
    pthread_mutex_lock(&fit_mu);
    fit_req++;
    pthread_cond_signal(&fit_go);
    pthread_mutex_unlock(&fit_mu);
    me->cycles++;
    next_cycle += FS_P;
    return 0;
}

/* foresight: the held command after tick j of this run, from the loop's ring. 1: found; 0: not written yet;
   -1: the loop has gone past j without writing it (the newest one before j is in hc, or the scenario's u0) */
/* Entry i of the loop's held commands, if it is there and complete: 1 (hc set), or 0 */
static int hold_read(int i, double hc[2])
{
    const struct fs_hold_ent *e = &loop->hold_ring[i % FS_HOLD_RING];
    uint64_t s0 = atomic_load_explicit(&e->seq, memory_order_acquire);
    struct fs_hold_rec hr;
    fs_words_load(&hr, e->w, sizeof hr);
    double c0 = hr.cmd[0], c1 = hr.cmd[1];
    int e_run = hr.run, e_tick = hr.tick;
    atomic_thread_fence(memory_order_acquire);
    if ((s0 & 1) || atomic_load_explicit(&e->seq, memory_order_relaxed) != s0 || e_run != run_no || e_tick != i) return 0;
    hc[0] = c0;
    hc[1] = c1;
    return 1;
}

static int held_of(int j, double hc[2])
{
    if (j < 0) {
        hc[0] = run->u0[0];
        hc[1] = run->u0[1];
        return 1;
    }
    for (int back = 0; back < FS_HOLD_RING; back++) {
        int i = j - back;
        if (i < 0) break;
        const struct fs_hold_ent *e = &loop->hold_ring[i % FS_HOLD_RING];
        uint64_t s0 = atomic_load_explicit(&e->seq, memory_order_acquire);
        struct fs_hold_rec hr;
        fs_words_load(&hr, e->w, sizeof hr);
        double c0 = hr.cmd[0], c1 = hr.cmd[1];
        int e_run = hr.run, e_tick = hr.tick;
        atomic_thread_fence(memory_order_acquire);
        int ok = !(s0 & 1) && atomic_load_explicit(&e->seq, memory_order_relaxed) == s0 && e_run == run_no &&
                 e_tick == i;
        if (ok) {
            hc[0] = c0;
            hc[1] = c1;
            if (back == 0) return 1;
            return -1;
        }
        if (back == 0) {
            /* not there: has the loop gone past j? (its present tick, under the object's sequence word) */
            uint64_t q0 = atomic_load_explicit(&loop->seq, memory_order_acquire);
            struct fs_cmd_rec lr;
            fs_words_load(&lr, loop->rec, sizeof lr);
            int l_run = lr.run, l_tick = lr.tick;
            atomic_thread_fence(memory_order_acquire);
            if ((q0 & 1) || atomic_load_explicit(&loop->seq, memory_order_relaxed) != q0) return 0;
            if (l_run != run_no || l_tick < j) return 0;
            /* the loop is at or past j: entry j may have been written since the first look */
            if (hold_read(j, hc)) return 1;
        }
    }
    hc[0] = run->u0[0];
    hc[1] = run->u0[1];
    return -1;
}

/* The cycle of tick k, if its observation (and foresight's held command of tick k - 1) is there. 1: done (run,
   or counted as missed); 0: not yet (tried again at the next slot); -1: the AI ends. */
static int rt_cycle(int k)
{
    const struct fs_obs_entry *e = &obs->e[k % FS_OBS_RING];
    uint64_t s0 = atomic_load_explicit(&e->seq, memory_order_acquire);
    struct fs_obs_rec ov;
    fs_words_load(&ov, e->w, sizeof ov);
    struct fs_meas m = ov.m;
    int e_run = ov.run, e_tick = ov.tick;
    atomic_thread_fence(memory_order_acquire);
    if ((s0 & 1) || atomic_load_explicit(&e->seq, memory_order_relaxed) != s0) {
        if (!cyc_seen_obs++) me->rt_wait_obs++;
        return 0;
    }
    if (e_run > run_no || (e_run == run_no && e_tick > k)) {
        /* gone: the cycle is not run */
        me->rt_missed_cycles++;
        next_cycle += FS_P;
        return 1;
    }
    if (e_run != run_no || e_tick != k) {
        /* not written yet: the AI is before fs_sim's frame of its tick */
        if (!cyc_seen_obs++) me->rt_wait_obs++;
        return 0;
    }
    if (fore) {
        double hc[2];
        int h = held_of(k - 1, hc);
        if (h == 0) {
            /* not written yet: the AI is before the loop's command of the tick before */
            if (!cyc_seen_hold++) me->rt_wait_hold++;
            return 0;
        }
        if (h < 0) me->rt_stale++;
        rt_in.sched[0].u[0] = hc[0];
        rt_in.sched[0].u[1] = hc[1];
        return rt_cycle_fore(&m, &rt_in) == 0 ? 1 : -1;
    }
    return cycle(&m, &rt_in) == 0 ? 1 : -1;
}

/* The AI's timer pulse of run value. 0, or -1: the AI ends. */
static int rt_pulse(int value)
{
    if (!rt || value != run_no || run_no == 0 || k_arm < 0) return 0;
    me->rt_cpus |= fs_cpu_bit();
    if (atomic_load_explicit(&run->ended, memory_order_acquire) == run_no ||
        atomic_load_explicit(&run->v_end[v], memory_order_acquire) >= 0) {
        rt_stop();
        return 0;
    }
    int k = k_arm;
    if (!cyc_wait && !rx_wait) {
        /* the first try of tick k's work */
        int due = fs_cycle_due(fs_tick_time(k), next_cycle);
        if (fore && due) {
            /* the schedule's pending commands, before anything is published; the held command comes later */
            const double none[2] = {0.0, 0.0};
            sched_begin(&rt_in, none);
        }
        rt_publish_cmds(k, fs_now_ns());
        cyc_wait = due;
        cyc_seen_obs = cyc_seen_hold = 0;
        rx_wait = fore && rxp.has && rxp.release_tick <= k;
    }
    if (rx_wait) {
        /* the reflex released in tick k, after the commands: named once its fit is done */
        if (!fit_idle()) return rt_arm_retry() == -1 ? -1 : 0;
        if (fit_rc != 0) {
            fprintf(stderr, "fs_ai %d: fit_reflex failed (release tick %d)\n", v, rxp.release_tick);
            return -1;
        }
        rt_publish_rx(fs_now_ns());
        rx_wait = 0;
    }
    if (cyc_wait) {
        int r = rt_cycle(k);
        if (r < 0) return -1;
        if (r == 0) return rt_arm_retry() == -1 ? -1 : 0;
        cyc_wait = 0;
    }
    return rt_arm(next_work_tick()) == -1 ? -1 : 0;
}

int main(int argc, char **argv)
{
    char name[64];
    int threads = 4, opt;
    while ((opt = getopt(argc, argv, "v:t:")) != -1) {
        if (opt == 'v') v = atoi(optarg);
        if (opt == 't') threads = atoi(optarg);
    }
    if (v < 0 || v >= FS_NV || threads < 1 || threads > FS_MAX_THREADS) {
        fprintf(stderr, "usage: fs_ai -v K (0 to %d) [-t THREADS (1 to %d)]\n", FS_NV - 1, FS_MAX_THREADS);
        return 2;
    }
    /* the start line, before anything that could end the process (S6 counts the AI's processes by it) */
    snprintf(name, sizeof name, "started (pid %d)", (int)getpid());
    say_line(name);
    /* the AI's priority, set while it is still root and never raised after it (decision 32) */
    struct sched_param sp = {.sched_priority = FS_PRIO_AI};
    if (pthread_setschedparam(pthread_self(), SCHED_RR, &sp) != 0) return die("priority");
    /* not root from here on (PLAN.md 5.1; privilege.h) */
    if (fs_not_root(FS_WHO_AI) != 0) return 1;
    fore = v == 3;
    /* foresight's memory, allocated once; its worker threads are meant to take the AI's priority (decision 13; S9 checks it) */
    if (fore && !(F = fs_foresee_new(threads))) return die("fs_foresee_new");

    run = fs_shm_open_ro("/fs-run", sizeof *run, 20000);
    if (!run) return die("/fs-run");
    if (run->magic != FS_RUN_MAGIC || run->version != FS_OBJ_VERSION) {
        fprintf(stderr, "fs_ai: /fs-run has the wrong magic number or version\n");
        return 1;
    }
    fs_shm_name(name, sizeof name, v, "obs");
    obs = fs_shm_open_ro(name, sizeof *obs, 20000);
    if (!obs) return die(name);
    fs_shm_name(name, sizeof name, v, "ai");
    /* a restarted AI: its object is there (fs_sim makes every object afresh before the AIs start, so an
       object that is there belongs to an AI of this batch) and names the run under way */
    me = fs_shm_open_rw(name, sizeof *me);
    int restarted = me && me->magic == FS_AI_MAGIC && me->version == FS_OBJ_VERSION &&
                    atomic_load_explicit(&run->state, memory_order_acquire) == FS_RUN_ACTIVE &&
                    atomic_load_explicit(&me->run, memory_order_acquire) != 0;
    if (!restarted) {
        if (!(me = fs_shm_create(name, sizeof *me))) return die(name);
        me->magic = FS_AI_MAGIC;
        me->version = FS_OBJ_VERSION;
        me->incarnation = 1;
        atomic_store_explicit(&me->run, 0, memory_order_release);
        atomic_store_explicit(&me->done_tick, -1, memory_order_release);
    } else {
        me->incarnation++;
    }
    me->pid = (int32_t)getpid();
    atomic_store_explicit(&me->back, 0, memory_order_release);
    snprintf(name, sizeof name, "fs-ai-%d", v);
    if (fs_server_attach(&srv, name) == -1) return die(name);
    /* foresight: the loop's object, for the held command (opened at the first run: the loop has made it
       by the time fs_sim starts a run, since fs_sim has connected to the loop's channel) */

    rxp = (struct rx_pend){0, 0, 0, 0};
    if (restarted) {
        run_no = atomic_load_explicit(&me->run, memory_order_acquire);
        pubno = atomic_load_explicit(&me->pubno, memory_order_acquire);
        rx_pubno = fs_ho_last_pubno(&me->ho);
        /* the grid as the reference accumulates it; the cycles before the restart time are not run */
        next_cycle = run->phase;
        while (next_cycle < run->t_restart) next_cycle += FS_P;
        if (fore) {
            fs_shm_name(name, sizeof name, v, "cmd");
            if (!(loop = fs_shm_open_ro(name, sizeof *loop, 20000))) return die(name);
        }
        /* real-time mode: the timer for the first cycle at or after the restart time, if the run goes on; whether
           this AI was ready by that cycle's slot is recorded (PLAN.md 4.3: if not, a late publication) */
        if (run->mode == FS_MODE_REALTIME && atomic_load_explicit(&run->ended, memory_order_acquire) != run_no) {
            int kc = fs_first_tick_cycle(next_cycle);
            me->rt_restart_tick = kc;
            me->rt_restart_late = fs_now_ns() > run->epoch_ns + (int64_t)kc * 1000000 + AI_SLOT_NS;
            if (rt_begin() == -1) return die("timer");
        }
        atomic_store_explicit(&me->back, run_no, memory_order_release);
    }
    for (;;) {
        int code, value;
        if (fs_server_pulse(&srv, &code, &value) == -1) return die("receive");
        if (code == FS_PULSE_EXIT) {
            say_line("ends: the batch is over (fs_sim's exit pulse)");
            return 0;
        }
        if (code == FS_PULSE_START) {
            /* real-time mode: a fit of the run before, if one is still going on, ends first */
            if (fit_made) {
                struct timespec one_ms = {0, 1000000L};
                while (!fit_idle()) nanosleep(&one_ms, NULL);
            }
            run_no = value;
            next_cycle = run->phase;
            npend = 0;
            pubno = 0;
            me->cycles = 0;
            if (fore) {
                if (!loop) {
                    fs_shm_name(name, sizeof name, v, "cmd");
                    if (!(loop = fs_shm_open_ro(name, sizeof *loop, 20000))) return die(name);
                    if (loop->magic != FS_CMD_MAGIC || loop->version != FS_OBJ_VERSION) {
                        fprintf(stderr, "fs_ai %d: the loop's object has the wrong magic number or version\n", v);
                        return 1;
                    }
                }
                /* a new run names no reflex: nothing of the run before can be adopted in this one */
                rxp.has = 0;
                me->rx_published = 0;
                atomic_store_explicit(&me->ho.header, 0, memory_order_release);
            }
            me->rt_missed_cycles = 0;
            me->rt_stale = 0;
            me->rt_wait_obs = me->rt_wait_hold = 0;
            me->rt_cpus = me->rt_fit_cpus = 0;
            me->rt_slot_lo_ns = INT64_MAX;
            me->rt_slot_hi_ns = INT64_MIN;
            me->rt_restart_late = 0;
            me->rt_restart_tick = -1;
            me->rx_first = rx_pubno + 1;
            atomic_store_explicit(&me->pubno, 0, memory_order_release);
            atomic_store_explicit(&me->done_tick, -1, memory_order_release);
            atomic_store_explicit(&me->back, 0, memory_order_release);
            rt = 0;
            rt_stop();
            if (run->mode == FS_MODE_REALTIME && rt_begin() == -1) return die("timer");
            atomic_store_explicit(&me->run, run_no, memory_order_release);
            continue;
        }
        if (code == FS_PULSE_TIMER) {
            if (rt_pulse(value) == -1) return die("real-time tick");
            continue;
        }
        if (code != FS_PULSE_TICK || run_no == 0 || rt) continue;
        int k = value;
        double t = fs_tick_time(k);
        /* foresight: the schedule of this tick's cycle, before anything is published (Foresight3.cycle:
           sched = [(0.0, self.cmd)] + [(ta - t, u) for the commands pending]) */
        struct fs_cycle_in in;
        int due = fs_cycle_due(t, next_cycle);
        if (fore && due) {
            uint64_t s0 = atomic_load_explicit(&loop->seq, memory_order_acquire);
            struct fs_cmd_rec lr;
            fs_words_load(&lr, loop->rec, sizeof lr);
            double hc[2] = {lr.hold_cmd[0], lr.hold_cmd[1]};
            int c_run = lr.run, c_tick = lr.tick;
            atomic_thread_fence(memory_order_acquire);
            if ((s0 & 1) || atomic_load_explicit(&loop->seq, memory_order_relaxed) != s0 || c_run != run_no ||
                c_tick != k - 1) {
                fprintf(stderr, "fs_ai %d: no held command of tick %d (the loop's object: run %d tick %d)\n", v, k - 1,
                        c_run, c_tick);
                return 1;
            }
            sched_begin(&in, hc);
        }
        /* what is released in this tick is published now, and never before: the command, then the reflex */
        publish_due(k, 0);
        /* the cycles due in this tick: the observation of this tick, the network, the release tick */
        while (fs_cycle_due(t, next_cycle)) {
            const struct fs_obs_entry *e = &obs->e[k % FS_OBS_RING];
            uint64_t s0 = atomic_load_explicit(&e->seq, memory_order_acquire);
            struct fs_obs_rec ov;
            fs_words_load(&ov, e->w, sizeof ov);
            struct fs_meas m = ov.m;
            int e_run = ov.run, e_tick = ov.tick;
            atomic_thread_fence(memory_order_acquire);
            if ((s0 & 1) || atomic_load_explicit(&e->seq, memory_order_relaxed) != s0 || e_run != run_no ||
                e_tick != k) {
                fprintf(stderr, "fs_ai %d: no observation for tick %d\n", v, k);
                return 1;
            }
            if (cycle(&m, &in) != 0) return 1;
        }
        atomic_store_explicit(&me->done_tick, k, memory_order_release);
    }
}
