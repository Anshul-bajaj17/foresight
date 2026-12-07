/*
 * fs_sim: the worlds and the time master (PLAN.md 2.1). One world per vehicle, each from the same
 * scenario with the same noise streams. Step mode (PLAN.md 2.4), tick k:
 *   1. each world senses: the frame (fast signals) and the observation of tick k are written;
 *   2. each AI with work in tick k (a release or a cycle; fs_sim follows its timing, fs_sched.h) is pulsed,
 *      and fs_sim waits until the AI's object says it is done with tick k: the AI has no channel to it;
 *   3. each loop is pulsed, and fs_sim waits for its "done" pulse;
 *   4. each world steps with its vehicle's command of tick k and is checked; a world that ends ends its
 *      vehicle's run.
 * This is fs/run.py's order: the frame of tick k, then the outputs released at k, then command k, which is
 * applied from k to k+1.
 *
 * Real-time mode (-R; PLAN.md 2.3): for each run fs_sim sets the run's epoch T0 (CLOCK_MONOTONIC, 300 ms ahead),
 * the mode and the CPU of real time (rt_cpu: -C, default FS_RT_CPU) in /fs-run and pulses START to every loop and
 * AI (and fs_fault with -K); each of them then arms its own timer from T0 (shm.h), and fs_sim, the loops and the
 * AIs' main threads are placed on that CPU, with priorities meant to order the three armed for slot k (T0 + k ms):
 * the loop's tick k - 1, then fs_sim's tick k, then the AI's work of tick k. fs_sim's own timer is armed for each
 * tick's time T0 + k ms in turn (and every tick
 * whose time has passed when a pulse arrives is run at once, so fs_sim never falls behind for good; those begun
 * after the next tick's time are counted, "sim late", and make the run not clean): at T0 + k ms it applies the
 * commands of tick k - 1 that the loops have written (a command that is not there, or not yet complete, means
 * that the one applied before is applied again, and a missed tick is counted and listed for that vehicle), steps
 * the worlds to k, and writes the frames and observations of tick k. It waits for nobody within the run. The
 * run ends as in step mode (every world ended, or the scenario's ticks done). fs_sim then says the run is over
 * (/fs-run ended), waits for fs_fault's kill (made on fs_fault's own timer at the kill's tick, even if every world
 * has ended before it) and the restarted AIs (kill runs), and for each loop to say its
 * counts are final, and prints the same result lines as in step mode, followed by what M4 reports (PLAN.md 8,
 * decision 23), never left silent: per vehicle, a line with its missed ticks, the publications the build's AI
 * makes by the vehicle's last tick ("expected", from the AI's timing and the kill as fs_sched.h computes them),
 * those published, adopted, adopted in their release tick, late, never seen, unadopted, the AI's missed cycles
 * and stale schedules, and what was adopted from before a kill; a line per late publication with what the loop
 * did until it adopted it; the missed ticks; and a verdict per scenario, "clean" when nothing was missed or late:
 * such a run computes exactly what a step run computes (PLAN.md 2.4), which S4 checks (tests/target/s04_realtime.sh).
 *
 *   fs_sim -s SCENARIOS [-V 0123] [-K] [-T] [-R [-M DIR] [-C CPU]] [cls:seed ...]
 *
 * -T (step mode; decision 37): record. At each tick fs_sim also writes, for each vehicle, what the viewer's stream
 * needs that the other objects do not carry into the truth object (truth.h), which only fs_rec may read, and a
 * final record when the vehicle's run ends; when the truth object's ring is full it waits, under its guard, for
 * fs_rec to take the oldest record. Written between the tick's commands and the step, it changes no value of the
 * run. Without -T nothing is written there and nothing waits on fs_rec. In step mode fs_sim makes the truth object
 * and fs_rec's (/fs-truth, /fs-rec) at start-up, as root, with -T or without, so that their owners and modes are
 * those of every step batch (S8); if it cannot, that ends it only with -T.
 *
 * -R prints the label of every timing first and the batch's number ("# realtime-batch N", also written into
 * the loops' sample files). -M DIR (M4): fs_sim's own work per tick (from its pulse's receipt to the frames
 * written), into DIR/m4-sim.txt, a new file (nothing of the system's timing is recorded), after a check of the
 * clock's resolution (decision 35), whose result goes only into that file.
 * -C CPU: the CPU of real-time mode (PLAN.md 2.1; default FS_RT_CPU), on which fs_sim, the loops and the AIs' main
 * threads run. After each run fs_sim prints, from their own records, where each of them ran ("# realtime-place"),
 * the times each armed ("# realtime-arm": each loop's first pulse from T0 and its period, the least and the most
 * of each AI's slots from their tick, and with a kill fs_fault's kill and the stall's end from their tick, all in
 * ns, "none" if not armed) and, per vehicle, the slot's order as the loop and the AI saw it ("# realtime-phase":
 * the loop's ticks done at an earlier pulse than their own, the AI's cycles that found the frame or the loop's
 * command of the tick before not yet written). The phase counts are information, not part of "clean".
 *
 * With no cls:seed, every scenario of the file. Kill scenarios are run only with -K, which needs fs_fault
 * and the AIs under fs_slm (PLAN.md 4): at the first tick at or after the kill time, before the AIs' work of
 * that tick, fs_sim asks fs_fault to kill the AIs and waits until it has; a dead AI's outputs not yet
 * published are lost and it starts no cycle before the restart time (fs_sched.h, decision 19); at its
 * first cycle at or after the restart time, fs_sim waits until the restarted AI says it is back
 * (its object's back and incarnation) and connects to it again. Without -K they are skipped. One line per vehicle run on standard output, in tests/data/reference-equiv.txt's format
 * (cls seed vehicle end t_end impact hard_ms brake3_ms trig v_end) with the run's digest (run.h) added;
 * for foresight also a comment line with the handover's counts (reflexes published by the AI, adopted by
 * the loop, of them in their release tick, rejected) and the loop's ticks by mode (0, 1, 2, 3, 5).
 *
 * What step mode also checks (S5, S6; read between ticks, while every AI and loop waits for its next pulse, so
 * nothing of a run's computation changes): per vehicle a line "# timing" with the ticks in which its AI's
 * publications were not the commands its timing releases in that tick (none while dead, no backlog at once after
 * a restart); for foresight a line "# header" with the reflexes the AI named in the header before their release
 * tick, after it, and the headers naming no slot. At each run's start, once every AI says it is in the run,
 * foresight's header must name nothing (decision 28), or fs_sim fails the batch. An AI that ends while it works
 * on a tick (fs_slm is configured to start another: a new incarnation) ends the batch with status 1 at once; and each wait
 * for another process (a loop, an AI, a restarted AI, fs_fault) is bounded by FS_SIM_GUARD_S, so a death fails
 * the batch at once rather than at the test script's time limit (real-time mode keeps its own bounds after the
 * start).
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>

#include "ipc.h"
#include "privilege.h"
#include "run.h"
#include "fs_sched.h"
#include "shm.h"
#include "ai_mirror.h"
#include "truth.h"

#define MAX_SCN 400

static struct fs_scenario scn[MAX_SCN];
static struct fs_world world[FS_NV];
static double us[FS_NV][FS_MAX_TICKS][2];

/* fs_sim's copy of an AI's timing (struct ai_mirror, ai_work()) is in ai_mirror.h, which fs_rec's host check
   (src/rec/rec_host.c) shares */

/* Waits until the AI restarted after a kill says it is back in run run_no (a new incarnation of the
   object), and connects to its channel again. limit_ms > 0 (real-time mode): give up after that long, with a
   message; 0 (step mode): wait as long as it takes. */
static int revive_ai(int v, const struct fs_ai_obj *ai, uint32_t gen, int run_no, int *coid, int limit_ms)
{
    char name[32];
    int64_t give_up = limit_ms > 0 ? fs_now_ns() + (int64_t)limit_ms * 1000000 : 0;
    while (!(atomic_load_explicit(&ai->back, memory_order_acquire) == run_no && ai->incarnation != gen)) {
        if (give_up && fs_now_ns() > give_up) {
            fprintf(stderr, "fs_sim: the AI of vehicle %d was not back in run %d after %d ms\n", v, run_no, limit_ms);
            return -1;
        }
        sched_yield();
    }
    if (*coid != -1) name_close(*coid);
    snprintf(name, sizeof name, "fs-ai-%d", v);
    if ((*coid = fs_name_open(name, 20000)) == -1) return -1;
    return 0;
}

static int die(const char *what)
{
    fprintf(stderr, "fs_sim: %s: %s\n", what, strerror(errno));
    return 1;
}

/* The guard on a wait for another process (DR-2): if a loop, an AI, a restarted AI or fs_fault has not done its
   part within FS_SIM_GUARD_S seconds, fs_sim says what it waited for and ends with status 1 at once, instead of
   waiting until the test script's limit stops it (a death fails the run). One alarm() armed per wait, never per
   poll; a bound far above any wait of a run that works. Nothing is timed by it. */
#define FS_SIM_GUARD_S 60
static const char *volatile guard_what = "";
static volatile sig_atomic_t guard_v = -1, guard_k = -1, guard_run = -1;

static size_t put_str(char *b, size_t n, const char *s)
{
    while (*s && n < 255) b[n++] = *s++;
    return n;
}

static size_t put_int(char *b, size_t n, long x)
{
    char t[24];
    int i = 0;
    if (x < 0 && n < 255) {
        b[n++] = '-';
        x = -x;
    }
    do {
        t[i++] = (char)('0' + x % 10);
        x /= 10;
    } while (x > 0 && i < 24);
    while (i > 0 && n < 255) b[n++] = t[--i];
    return n;
}

/* SIGALRM: only async-signal-safe calls */
static void guard_expired(int sig)
{
    char b[256];
    size_t n = put_str(b, 0, "fs_sim: nothing within ");
    n = put_int(b, n, FS_SIM_GUARD_S);
    n = put_str(b, n, " s while waiting for ");
    n = put_str(b, n, guard_what);
    if (guard_v >= 0) {
        n = put_str(b, n, ", vehicle ");
        n = put_int(b, n, guard_v);
    }
    if (guard_k >= 0) {
        n = put_str(b, n, ", tick ");
        n = put_int(b, n, guard_k);
    }
    n = put_str(b, n, ", run ");
    n = put_int(b, n, guard_run);
    n = put_str(b, n, ": the batch fails\n");
    ssize_t w = write(STDERR_FILENO, b, n);
    (void)w;
    (void)sig;
    _exit(1);
}

/* arms the guard for the wait that follows (v, k: -1 when the wait is not one vehicle's, or not a tick's) */
static void guard(const char *what, int v, int k, int run_no)
{
    guard_what = what;
    guard_v = v;
    guard_k = k;
    guard_run = run_no;
    alarm(FS_SIM_GUARD_S);
}

static void guard_off(void)
{
    alarm(0);
}

/* -T (record; truth.h): the truth object and fs_rec's, made at start-up in step mode; the records written */
static struct fs_truth_obj *truth;
static const struct fs_recack_obj *recack;
static int recording;
static int64_t truth_n;

/* One record into the truth object. Record i is written over record i - FS_TRUTH_RING only once fs_rec has taken
   that one: until then fs_sim waits, under its guard, between two ticks (nothing of the run is computed while it
   waits; only with -T) */
static void truth_put(const struct fs_truth *r)
{
    if (truth_n - atomic_load_explicit(&recack->taken, memory_order_acquire) >= FS_TRUTH_RING) {
        guard("the recorder to take the truth object's records", r->vehicle, r->tick, r->run);
        while (truth_n - atomic_load_explicit(&recack->taken, memory_order_acquire) >= FS_TRUTH_RING) sched_yield();
        guard_off();
    }
    fs_truth_write(truth, truth_n++, r);
}

/* A loop's record, copied from its words with no sequence check: for a tick or a run fs_sim has waited for the
   loop to be done with (seqword.h, PLAN.md decision 68) */
static struct fs_cmd_rec cmd_rec(const struct fs_cmd_obj *c)
{
    struct fs_cmd_rec r;
    fs_words_load(&r, c->rec, sizeof r);
    return r;
}

/* An AI's last publication, the same way */
static struct fs_ai_pub ai_pub(const struct fs_ai_obj *a)
{
    struct fs_ai_pub p;
    fs_words_load(&p, a->pub, sizeof p);
    return p;
}

/* foresight's slot, copied for a look at it: in step mode between ticks (the header's check, "# header"), in
   real-time mode once the run is over (its summary) */
static struct fs_ho_copy slot_view;

/* Vehicle v's record of tick k (final 0: its world before the step), or its final record (final 1, k the ticks run:
   its world after the last step), from its world, its loop's object and fs_sim's copy of its AI's timing */
static void truth_record(int run_no, const struct fs_scenario *s, int nactive, int v, int k, int final,
                         const struct fs_cmd_obj *c, uint32_t *adopted, uint32_t *rx_adopted, const struct ai_mirror *m)
{
    struct fs_truth r;
    struct fs_cmd_rec cr = cmd_rec(c);
    fs_truth_fill(&r, run_no, s, nactive, v, k, final, &world[v], &cr, c->adopted, adopted, rx_adopted, m->npend,
                  m->npend > 0 ? m->rel[0] : 0);
    truth_put(&r);
}

static int longest(double (*u)[2], int n, double thr)
{
    int best = 0, cur = 0;
    for (int k = 0; k < n; k++) {
        cur = u[k][1] <= thr ? cur + 1 : 0;
        if (cur > best) best = cur;
    }
    return best;
}

static void hexf(char *buf, size_t n, int has, double v)
{
    if (has) snprintf(buf, n, "%a", v);
    else snprintf(buf, n, "none");
}

/* ---- real-time mode (PLAN.md 2.3) ---- */

#define RT_LEAD_NS 300000000LL         /* T0: 300 ms after the run's parameters are written */
#define RT_MISS_LIST 16                /* missed ticks listed by number, per vehicle and run */
#define RT_REL_MAX (2 * FS_LATE_MAX)   /* release ticks kept per run (one per 100 ms cycle at most) */
#define RT_REVIVE_MS 20000             /* real-time mode: how long fs_sim waits for a restarted AI */

static struct fs_rt_timer tm = {.self = -1};

/* -M DIR (real-time mode): fs_sim's own samples, per tick: from its pulse's receipt to the frames written (its
   work), in us; written to DIR/m4-sim.txt at the end. Nothing of the system's timing is recorded. */
#define SIM_M_MAX 700000
static const char *sim_mdir;
static int32_t (*sim_m)[2];            /* -M: per tick, the run and fs_sim's own work (us); nothing of the system's */
static long sim_n, sim_drop;
static int64_t clk_res, clk_step;      /* -M: the clock's resolution (clock_getres) and the smallest step seen, ns */
static int clk_check = -2;             /* -M: fs_clock_check()'s result: 0 ok, 1 failed, -1 no answer */

/* The releases at tick k of the build's AI (fs_sched.h, decision 19), as ai_work() follows them: their number */
static int mirror_releases(struct ai_mirror *a, int k)
{
    double t = fs_tick_time(k);
    int nrel = 0;
    while (a->npend > 0 && a->rel[0] <= k) {
        memmove(&a->rel[0], &a->rel[1], sizeof a->rel[0] * (size_t)(a->npend - 1));
        a->npend--;
        nrel++;
    }
    while (fs_cycle_due(t, a->next_cycle)) {
        if (a->dead && a->next_cycle < a->t_restart) {
            a->next_cycle += FS_P;
            continue;
        }
        a->dead = 0;
        if (a->npend < MAX_PEND) a->rel[a->npend++] = fs_first_tick_release(a->next_cycle + FS_L);
        a->next_cycle += FS_P;
    }
    return nrel;
}

static int set_prio(int prio, int policy)
{
    struct sched_param sp = {.sched_priority = prio};
    return pthread_setschedparam(pthread_self(), policy, &sp) == 0 ? 0 : -1;
}

/* waits, at fs_sim's step priority (FS_PRIO_SIM_STEP, below the AIs' FS_PRIO_AI), until *word == want or ms have
   passed: 0 or -1 */
static int wait_word(const _Atomic int32_t *word, int32_t want, int ms)
{
    struct timespec one_ms = {0, 1000000L};
    for (int i = 0; i < ms; i++) {
        if (atomic_load_explicit(word, memory_order_acquire) == want) return 0;
        nanosleep(&one_ms, NULL);
    }
    return atomic_load_explicit(word, memory_order_acquire) == want ? 0 : -1;
}

/* The objects and channels of the batch, for a run in real-time mode */
struct sim_io {
    struct fs_run_obj *run;
    struct fs_frame_obj **frame;
    struct fs_obs_obj **obs;
    const struct fs_cmd_obj **cmd;
    const struct fs_ai_obj **ai;
    const int *active;
    int *ai_co;
    struct fs_server *srv;
    const struct fs_fault_obj *fault;
    int kills;
};

/* a time armed, as the arm line gives it (ns), or "none" */
static void print_arm(int64_t ns)
{
    if (ns == FS_ARM_NONE) printf("none");
    else printf("%lld", (long long)ns);
}

/* One run in real-time mode, its loops and AIs ready (their timers armed for T0): the ticks, the end, the lines.
   0, or 1 (fs_sim ends). */
static int rt_run(const struct sim_io *io, const struct fs_scenario *s, int run_no)
{
    struct fs_run_obj *run = io->run;
    const int *active = io->active;
    int live[FS_NV], n[FS_NV], nlive = 0, missed[FS_NV], miss_k[FS_NV][RT_MISS_LIST], expected[FS_NV];
    double prev_u[FS_NV][2];
    struct ai_mirror mir[FS_NV];
    uint32_t gen[FS_NV] = {0};
    int k_kill = s->has_kill ? fs_first_tick_at(s->t_kill) : -1;
    int with_kill = io->kills && s->has_kill;
    uint32_t d0 = with_kill ? atomic_load_explicit(&io->fault->done, memory_order_acquire) : 0;
    uint32_t late0 = with_kill ? io->fault->rt_late : 0;
    int rt_kind = 0;
    for (int v = 0; v < FS_NV; v++) {
        live[v] = active[v];
        nlive += live[v];
        n[v] = 0;
        missed[v] = 0;
        expected[v] = 0;
        prev_u[v][0] = s->u0[0];
        prev_u[v][1] = s->u0[1];
        mir[v].next_cycle = s->phase;
        mir[v].npend = 0;
        mir[v].dead = mir[v].revive = 0;
        mir[v].t_restart = s->t_restart;
        if (active[v]) {
            fs_world_init(&world[v], s);
            gen[v] = io->ai[v]->incarnation;
        }
    }
    int late_start = fs_now_ns() > run->epoch_ns;
    int sim_late = 0;                  /* ticks fs_sim began after T0 + (j + 1) ms: behind its own time */
    uint32_t sim_cpus = 0;             /* the CPUs fs_sim ran its ticks on (PLAN.md 2.1) */
    int sim_late_v[FS_NV] = {0};       /* of them, those in which the vehicle's run was still going */
    static int rel3[RT_REL_MAX];       /* foresight: the release ticks of the publications the build's AI makes */
    int nrel3 = 0;
    if (fs_rt_timer_new(&tm, io->srv, FS_PRIO_SIM, run_no) == -1) return die("timer_create");
    /* one expiry per tick, armed again for the next tick's time after each: fs_sim takes its ticks from the
       clock, not from the number of pulses, so a pulse that comes late, or one fewer than the ticks, never puts
       it behind T0 + j ms for good */
    if (fs_rt_timer_arm(&tm, run->epoch_ns, 0) == -1) return die("timer_settime");
    if (set_prio(FS_PRIO_SIM, SCHED_FIFO) != 0) return die("priority");
    int j = 0, over = 0;
    while (!over) {
        int code, value;
        if (fs_server_pulse(io->srv, &code, &value) == -1) return die("receive");
        if (code != FS_PULSE_TIMER || value != run_no) continue;
        /* every tick that is due by now, in order, none before its time (T0 + j ms): after a hold fs_sim catches
           up with its time instead of falling behind it for good; a tick begun after the next one's time is
           counted (sim_late) */
        int64_t t_recv = fs_now_ns();
        while (!over && t_recv >= run->epoch_ns + (int64_t)j * 1000000) {
            if (t_recv > run->epoch_ns + (int64_t)(j + 1) * 1000000) {
                sim_late++;
                for (int v = 0; v < FS_NV; v++)
                    if (live[v]) sim_late_v[v]++;
            }
            /* the commands of tick j - 1, as the loops have written them; the worlds to tick j */
            for (int v = 0; j >= 1 && v < FS_NV; v++) {
                if (!live[v]) continue;
                const struct fs_cmd_obj *c = io->cmd[v];
                uint64_t s0 = atomic_load_explicit(&c->seq, memory_order_acquire);
                struct fs_cmd_rec cr;
                fs_words_load(&cr, c->rec, sizeof cr);
                double u[2] = {cr.u[0], cr.u[1]};
                int c_run = cr.run, c_tick = cr.tick;
                atomic_thread_fence(memory_order_acquire);
                if ((s0 & 1) || atomic_load_explicit(&c->seq, memory_order_relaxed) != s0 || c_run != run_no ||
                    c_tick != j - 1) {
                    /* a missed tick: the command applied before is applied again */
                    if (missed[v] < RT_MISS_LIST) miss_k[v][missed[v]] = j - 1;
                    missed[v]++;
                    u[0] = prev_u[v][0];
                    u[1] = prev_u[v][1];
                }
                us[v][j - 1][0] = prev_u[v][0] = u[0];
                us[v][j - 1][1] = prev_u[v][1] = u[1];
                fs_world_step(&world[v], u);
                if (world[v].end) {
                    live[v] = 0;
                    nlive--;
                    n[v] = j;
                    atomic_store_explicit(&run->v_end[v], j, memory_order_release);
                }
            }
            if (j >= s->n_ticks)
                for (int v = 0; v < FS_NV; v++)
                    if (live[v]) {
                        live[v] = 0;
                        nlive--;
                        n[v] = s->n_ticks;
                        atomic_store_explicit(&run->v_end[v], s->n_ticks, memory_order_release);
                    }
            if (nlive == 0) {
                over = 1;
                break;
            }
            /* the kill, between tick j - 1 and tick j (fs_fault's own timer): the build's AI has no work from it */
            if (j == k_kill)
                for (int v = 0; v < FS_NV; v++) {
                    mir[v].dead = 1;
                    mir[v].npend = 0;
                }
            for (int v = 0; v < FS_NV; v++) {
                if (!live[v]) continue;
                struct fs_meas m;
                int nrel = mirror_releases(&mir[v], j);
                expected[v] += nrel;
                for (int q = 0; v == 3 && q < nrel && nrel3 < RT_REL_MAX; q++) rel3[nrel3++] = j;
                fs_world_sense(&world[v], &m);
                struct fs_frame_obj *fr = io->frame[v];
                struct fs_frame_rec fv;
                memset(&fv, 0, sizeof fv);
                fv.run = run_no;
                fv.tick = j;
                fv.t = m.t;
                fv.fast = m.fast;
                atomic_store_explicit(&fr->seq, fr->seq + 1, memory_order_relaxed);
                atomic_thread_fence(memory_order_release);
                fs_words_store(fr->w, &fv, sizeof fv);
                atomic_store_explicit(&fr->seq, fr->seq + 1, memory_order_release);
                struct fs_obs_entry *e = &io->obs[v]->e[j % FS_OBS_RING];
                struct fs_obs_rec ov;
                memset(&ov, 0, sizeof ov);
                ov.run = run_no;
                ov.tick = j;
                ov.m = m;
                atomic_store_explicit(&e->seq, e->seq + 1, memory_order_relaxed);
                atomic_thread_fence(memory_order_release);
                fs_words_store(e->w, &ov, sizeof ov);
                atomic_store_explicit(&e->seq, e->seq + 1, memory_order_release);
            }
            if (sim_m) {
                if (sim_n < SIM_M_MAX) {
                    int64_t t_done = fs_now_ns();
                    sim_m[sim_n][0] = run_no;
                    sim_m[sim_n][1] = (int32_t)((t_done - t_recv) / 1000);
                    sim_n++;
                } else {
                    sim_drop++;
                }
            }
            j++;
            sim_cpus |= fs_cpu_bit();
            t_recv = fs_now_ns();
        }
        if (!over && fs_rt_timer_arm(&tm, run->epoch_ns + (int64_t)j * 1000000, 0) == -1) return die("timer_settime");
    }
    /* the run is over: fs_sim no longer runs above the others, and waits for what is left */
    atomic_store_explicit(&run->ended, run_no, memory_order_release);
    if (fs_rt_timer_arm(&tm, 0, 0) == -1) return die("timer_settime");
    if (set_prio(FS_PRIO_SIM_STEP, SCHED_RR) != 0) return die("priority");
    if (with_kill) {
        /* fs_fault kills on its own timer at the kill's tick, even when every world has ended before it */
        struct timespec one_ms = {0, 1000000L};
        int i = 0, limit = (k_kill > j ? k_kill - j : 0) + 10000;
        while (atomic_load_explicit(&io->fault->done, memory_order_acquire) == d0 && i++ < limit) nanosleep(&one_ms, NULL);
        if (atomic_load_explicit(&io->fault->done, memory_order_acquire) == d0) {
            fprintf(stderr, "fs_sim: fs_fault did not kill the AIs in run %d (%s %ld)\n", run_no, s->cls, s->seed);
            return 1;
        }
        rt_kind = io->fault->rt_kind;
        if (rt_kind == 1) {
            /* killed: fs_slm is configured to start them again */
            for (int v = 0; v < FS_NV; v++)
                if (active[v] && revive_ai(v, io->ai[v], gen[v], run_no, &io->ai_co[v], RT_REVIVE_MS) == -1)
                    return 1;
        } else {
            /* stopped (fs_fault -S): continued by fs_fault, nothing to restart */
            i = 0;
            while (atomic_load_explicit(&io->fault->done, memory_order_acquire) - d0 < 2u && i++ < 10000)
                nanosleep(&one_ms, NULL);
            if (atomic_load_explicit(&io->fault->done, memory_order_acquire) - d0 < 2u) {
                fprintf(stderr, "fs_sim: fs_fault did not continue the AIs in run %d (%s %ld)\n", run_no, s->cls,
                        s->seed);
                return 1;
            }
        }
    }
    for (int v = 0; v < FS_NV; v++)
        if (active[v] && wait_word(&io->cmd[v]->rt_final, run_no, 5000) != 0) {
            fprintf(stderr, "fs_sim: the loop of vehicle %d did not finish run %d (%s %ld)\n", v, run_no, s->cls, s->seed);
            return 1;
        }
    /* every AI started again only after fs_fault's kill: an AI that ended otherwise during the run
       ends the batch, as in step mode */
    for (int v = 0; v < FS_NV; v++) {
        uint32_t want = gen[v] + (rt_kind == 1 ? 1u : 0u);
        if (active[v] && io->ai[v]->incarnation != want) {
            fprintf(stderr, "fs_sim: the AI of vehicle %d ended outside fs_fault's kill in run %d (%s %ld): incarnation %u, "
                            "%u expected\n", v, run_no, s->cls, s->seed, io->ai[v]->incarnation, want);
            return 1;
        }
    }

    /* the result lines, as in step mode */
    for (int v = 0; v < FS_NV; v++) {
        if (!active[v]) continue;
        const struct fs_world *w = &world[v];
        char te[40], im[40], tr[40], ve[40];
        hexf(te, sizeof te, 1, w->end ? w->end_t : (double)n[v] * FS_DT);
        hexf(im, sizeof im, 1, w->end ? w->end_impact : 0.0);
        struct fs_cmd_rec cr = cmd_rec(io->cmd[v]);
        hexf(tr, sizeof tr, v != 0 && cr.has_trig, cr.first_trig);
        hexf(ve, sizeof ve, 1, w->x[X_VX]);
        printf("%s %ld %s %s %s %s %d %d %s %s %016llx\n", s->cls, s->seed, FS_VEHICLE_NAMES[v], FS_END_NAMES[w->end], te,
               im, longest(us[v], n[v], -5.0), longest(us[v], n[v], -3.0), tr, ve,
               (unsigned long long)fs_run_digest(us[v], n[v], w->x));
    }
    /* M4: per vehicle, every count; the late publications and missed ticks one by one */
    char unclean[128] = "";
    for (int v = 0; v < FS_NV; v++) {
        if (!active[v]) continue;
        const struct fs_cmd_obj *c = io->cmd[v];
        const struct fs_ai_obj *a = io->ai[v];
        const struct fs_cmd_rec cr = cmd_rec(c);
        const char *vn = FS_VEHICLE_NAMES[v];
        int last = n[v] - 1;
        long cP = (long)atomic_load_explicit(&a->pubno, memory_order_acquire), cA = c->adopted, cR = c->cmd_at_release;
        long cK = c->cmd_skipped, cE = cP > cA + cK && ai_pub(a).release_tick > last ? 1 : 0, cU = cP - cA - cK - cE;
        long rP = 0, rA = 0, rR = 0, rJ = 0, rK = 0, rE = 0, rU = 0;
        if (v == 3) {
            uint64_t hw = atomic_load_explicit(&a->ho.header, memory_order_acquire);
            rP = a->rx_published;
            rA = cr.rx_adopted;
            rR = cr.rx_at_release;
            rJ = cr.rx_rejected;
            rK = c->rx_skipped;
            if (hw != 0 && (hw & 3u) < FS_HO_SLOTS) fs_ho_slot_get(&a->ho, (int)(hw & 3u), &slot_view);
            rE = rP > rA + rJ + rK && hw != 0 && (hw & 3u) < FS_HO_SLOTS && slot_view.body.release_tick > last;
            rU = rP - rA - rJ - rK - rE;
        }
        /* expected but never published by the vehicle's last tick (late, PLAN.md 6.7; also those lost at the kill) */
        long cQ = expected[v] > cP - cE ? expected[v] - (cP - cE) : 0;
        long rQ = v == 3 && expected[v] > rP - rE ? expected[v] - (rP - rE) : 0;
        int rs_late = rt_kind == 1 && a->rt_restart_late;
        int clean = missed[v] == 0 && c->rt_skipped == 0 && cA == expected[v] && cR == cA && cK == 0 && cU == 0 &&
                    cQ == 0 && a->rt_missed_cycles == 0 && a->rt_stale == 0 && c->dead_adopted == 0 && sim_late_v[v] == 0 &&
                    !rs_late && c->late_more == 0 &&
                    (v != 3 || (rA == expected[v] && rR == rA && rJ == 0 && rK == 0 && rU == 0 && rQ == 0));
        if (!clean) {
            size_t l = strlen(unclean);
            snprintf(unclean + l, sizeof unclean - l, " %s", vn);
        }
        printf("# realtime %s %ld %s: missed ticks %d; loop skipped %u; commands expected %d published %ld adopted %ld "
               "at-release %ld late %ld skipped %ld unadopted %ld after-end %ld never-published %ld; cycles %u missed %u "
               "stale %u; dead %u; ticks %d; loop ran %u; sim late %d; restart late %d",
               s->cls, s->seed, vn, missed[v], c->rt_skipped, expected[v], cP, cA, cR, cA - cR, cK, cU, cE, cQ, a->cycles,
               a->rt_missed_cycles, a->rt_stale, c->dead_adopted, n[v], c->rt_ticks, sim_late_v[v], rs_late);
        if (v == 3)
            printf("; reflexes published %ld adopted %ld at-release %ld late %ld rejected %ld skipped %ld unadopted %ld "
                   "after-end %ld never-published %ld", rP, rA, rR, rA - rR, rJ, rK, rU, rE, rQ);
        printf("\n");
        /* the slot's order (PLAN.md 2.3), as the loop and the AI saw it: information, not part of "clean" */
        printf("# realtime-phase %s %ld %s: loop ticks done at an earlier pulse than their own %u; AI cycles that found "
               "their frame not yet written %u, the loop's command of the tick before not yet written %u\n", s->cls,
               s->seed, vn, c->rt_early, a->rt_wait_obs, a->rt_wait_hold);
        if (missed[v] > 0) {
            printf("# missed %s %ld %s: ticks", s->cls, s->seed, vn);
            for (int i = 0; i < missed[v] && i < RT_MISS_LIST; i++) printf(" %d", miss_k[v][i]);
            if (missed[v] > RT_MISS_LIST) printf(" and %d more", missed[v] - RT_MISS_LIST);
            printf("\n");
        }
        /* every late adoption, reflexes first (room for every publication a run can have: late-more stays 0) */
        for (int kind = 0; kind < 2; kind++) {
            uint32_t nl = kind == 0 ? c->nlate_rx : c->nlate_cmd;
            const struct fs_late *Ls = kind == 0 ? c->late_rx : c->late_cmd;
            for (uint32_t i = 0; i < nl && i < FS_LATE_MAX; i++) {
                const struct fs_late *L = &Ls[i];
                printf("# late %s %ld %s %s: release tick %d adopted %d; modes 0/1/2/3/5 %u/%u/%u/%u/%u; AI late %u; "
                       "reflex valid %u; loop not run %u\n",
                       s->cls, s->seed, vn, kind == 0 ? "reflex" : "command", L->release_tick, L->adopt_tick,
                       L->modes[0], L->modes[1], L->modes[2], L->modes[3], L->modes[5], L->ai_late, L->rx_valid,
                       L->not_run);
            }
        }
        printf("# late-more %s %ld %s: %u\n", s->cls, s->seed, vn, c->late_more);
        /* foresight: each reflex the build's AI makes by the vehicle's last tick that was neither adopted in its
           release tick nor late (never published, never seen, rejected, left unadopted): what the loop did from its
           release tick to the next reflex adopted, the vehicle's end or the kill (decision 23) */
        for (int q = 0; v == 3 && q < nrel3; q++) {
            int r = rel3[q], described = 0;
            if (r < 0 || r > last || r >= FS_MAX_TICKS) continue;
            if (c->rt_tinfo[r] & FS_TI_RX_ATREL) continue;
            for (uint32_t i = 0; i < c->nlate_rx && i < FS_LATE_MAX; i++)
                if (c->late_rx[i].release_tick == r) described = 1;
            if (described) continue;
            int end = n[v], a;
            const char *until = "the vehicle's end";
            if (k_kill > r && k_kill < end) {
                end = k_kill;
                until = "the kill";
            }
            for (a = r + 1; a < end; a++)
                if (c->rt_tinfo[a] & FS_TI_RX_ADOPT) break;
            if (a < end) until = "a later reflex adopted";
            else a = end;
            struct fs_late L;
            memset(&L, 0, sizeof L);
            fs_late_fill(c->rt_tinfo, r, a, &L);
            printf("# unadopted %s %ld %s reflex: release tick %d until %d (%s); modes 0/1/2/3/5 %u/%u/%u/%u/%u; AI late %u; "
                   "reflex valid %u; loop not run %u\n", s->cls, s->seed, vn, r, a, until, L.modes[0], L.modes[1],
                   L.modes[2], L.modes[3], L.modes[5], L.ai_late, L.rx_valid, L.not_run);
        }
    }
    if (with_kill)
        printf("# realtime-kill %s %ld: %s by fs_fault at tick %d (begun after the AIs' slot of that tick: %s); "
               "incarnations %u/%u/%u/%u; restarted AIs not ready by their first cycle's slot: %d %d %d %d (tick %d %d %d "
               "%d)\n",
               s->cls, s->seed, rt_kind == 1 ? "killed" : "stopped", k_kill, io->fault->rt_late != late0 ? "yes" : "no",
               io->ai[0]->incarnation, io->ai[1]->incarnation, io->ai[2]->incarnation, io->ai[3]->incarnation,
               rt_kind == 1 && io->ai[0]->rt_restart_late, rt_kind == 1 && io->ai[1]->rt_restart_late,
               rt_kind == 1 && io->ai[2]->rt_restart_late, rt_kind == 1 && io->ai[3]->rt_restart_late,
               io->ai[0]->rt_restart_tick, io->ai[1]->rt_restart_tick, io->ai[2]->rt_restart_tick,
               io->ai[3]->rt_restart_tick);
    /* where fs_sim, the loops and the AIs ran (PLAN.md 2.1), from their own records: the CPUs as bit masks */
    printf("# realtime-place %s %ld: cpu %d; fs_sim 0x%x; loops", s->cls, s->seed, run->rt_cpu, sim_cpus);
    for (int v = 0; v < FS_NV; v++)
        if (active[v]) printf(" %s 0x%x placed %d", FS_VEHICLE_NAMES[v], io->cmd[v]->rt_cpus, io->cmd[v]->rt_pin);
    printf("; AIs' main threads");
    for (int v = 0; v < FS_NV; v++)
        if (active[v]) printf(" %s 0x%x placed %d", FS_VEHICLE_NAMES[v], io->ai[v]->rt_cpus, io->ai[v]->rt_pin);
    if (active[3])
        printf("; foresight's fit 0x%x, its threads made before the main thread was placed %d", io->ai[3]->rt_fit_cpus,
               io->ai[3]->rt_fit_free);
    printf("\n");
    /* the times each armed (PLAN.md 2.3), from their own records, in ns: each loop's first pulse from T0 and its
       period; the least and the most of each AI's slots from their tick; fs_fault's kill and the stall's end from
       their tick */
    printf("# realtime-arm %s %ld: loops", s->cls, s->seed);
    for (int v = 0; v < FS_NV; v++)
        if (active[v]) {
            printf(" %s ", FS_VEHICLE_NAMES[v]);
            print_arm(io->cmd[v]->rt_arm_first_ns);
            printf(" ");
            print_arm(io->cmd[v]->rt_arm_period_ns);
        }
    printf("; AIs");
    for (int v = 0; v < FS_NV; v++)
        if (active[v]) {
            int none = io->ai[v]->rt_slot_lo_ns > io->ai[v]->rt_slot_hi_ns;
            printf(" %s ", FS_VEHICLE_NAMES[v]);
            print_arm(none ? FS_ARM_NONE : io->ai[v]->rt_slot_lo_ns);
            printf(" ");
            print_arm(none ? FS_ARM_NONE : io->ai[v]->rt_slot_hi_ns);
        }
    printf("; fs_fault ");
    print_arm(with_kill ? io->fault->rt_arm_kill_ns : FS_ARM_NONE);
    printf(" ");
    print_arm(with_kill ? io->fault->rt_arm_end_ns : FS_ARM_NONE);
    printf("\n");
    if (late_start) printf("# realtime-start %s %ld: the processes were ready only after T0\n", s->cls, s->seed);
    printf("# realtime-sim %s %ld: ticks %d, begun after their next tick's time %d\n", s->cls, s->seed, j, sim_late);
    if (active[3]) {
        const struct fs_cmd_rec c = cmd_rec(io->cmd[3]);
        printf("# foresight %s %ld: reflexes published %u adopted %u at-release %u rejected %u; modes %u/%u/%u/%u/%u\n",
               s->cls, s->seed, io->ai[3]->rx_published, c.rx_adopted, c.rx_at_release, c.rx_rejected, c.modes[0],
               c.modes[1], c.modes[2], c.modes[3], c.modes[5]);
    }
    if (unclean[0]) printf("# realtime %s %ld: not clean:%s\n", s->cls, s->seed, unclean);
    else printf("# realtime %s %ld: clean\n", s->cls, s->seed);
    fflush(stdout);
    return 0;
}

int main(int argc, char **argv)
{
    const char *spath = NULL;
    int active[FS_NV] = {1, 1, 1, 1}, nscn = 0, r, opt, kills = 0, rt = 0;
    char err[256], name[64];
    int cpu = -1;
    while ((opt = getopt(argc, argv, "s:V:KTRM:C:")) != -1) {
        if (opt == 'T') recording = 1;
        if (opt == 'M') sim_mdir = optarg;
        if (opt == 'C') cpu = atoi(optarg);
        if (opt == 's') spath = optarg;
        if (opt == 'K') kills = 1;
        if (opt == 'R') rt = 1;
        if (opt == 'V') {
            memset(active, 0, sizeof active);
            for (char *p = optarg; *p; p++)
                if (*p >= '0' && *p < '0' + FS_NV) active[*p - '0'] = 1;
        }
    }
    if (!spath) {
        fprintf(stderr, "usage: fs_sim -s SCENARIOS [-V 0123] [-K] [-T] [-R [-M DIR] [-C CPU]] [cls:seed ...]\n");
        return 2;
    }
    if (sim_mdir && strlen(sim_mdir) > 400) {
        fprintf(stderr, "fs_sim: -M: the directory's name is too long (400 characters at most)\n");
        return 1;
    }
    if (rt && recording) {
        fprintf(stderr, "fs_sim: -T records step mode only\n");
        return 2;
    }
    /* step mode: the truth object and fs_rec's (truth.h), made now, as root, so that they can be given fs_rec's
       group; the loops, the AIs and fs_fault are not to open them (S8). fs_sim keeps both mappings and only reads
       fs_rec's. With -T a failure ends fs_sim; without it they are not used, so the batch goes on and says so (S8
       then finds no object and fails) */
    if (!rt) {
        struct fs_recack_obj *ra = NULL;
        truth = fs_shm_create_owned(FS_TRUTH_NAME, sizeof *truth, FS_UID_SIM, FS_UID_REC, FS_TRUTH_MODE);
        if (truth) ra = fs_shm_create_owned(FS_RECACK_NAME, sizeof *ra, FS_UID_SIM, FS_UID_REC, FS_RECACK_MODE);
        if (!truth || !ra) {
            if (recording) return die(!truth ? FS_TRUTH_NAME : FS_RECACK_NAME);
            fprintf(stderr, "fs_sim: %s could not be made (%s): this batch makes no truth object (it does not record)\n",
                    !truth ? FS_TRUTH_NAME : FS_RECACK_NAME, strerror(errno));
            truth = NULL;
        } else {
            ra->magic = FS_RECACK_MAGIC;
            ra->version = FS_OBJ_VERSION;
            recack = ra;
            truth->magic = FS_TRUTH_MAGIC;
            truth->version = FS_OBJ_VERSION;
            atomic_store_explicit(&truth->recording, recording, memory_order_release);
        }
    }
    if (rt && sim_mdir) {
        if (!(sim_m = calloc(SIM_M_MAX, sizeof *sim_m))) return die("calloc");
        memset(sim_m, 0, SIM_M_MAX * sizeof *sim_m);
        /* the clock's resolution, before measuring (decision 35): into the samples file only */
        clk_check = fs_clock_check(&clk_res, &clk_step, 10000);
    }
    /* real-time mode: fs_sim, the loops and the AIs' main threads on one CPU (PLAN.md 2.1, decision 33) */
    if (rt && cpu < 0) cpu = FS_RT_CPU;
    /* not root from here on (PLAN.md 5.1; privilege.h). The objects of an earlier batch that belong to another
       user (a loop's, an AI's) are removed by the test script, as root (lib.sh kill_leftovers): fs_sim, no longer
       root, does not rely on removing them below */
    if (fs_not_root(FS_WHO_SIM) != 0) return 1;
    if (cpu >= 0 && fs_run_on_cpu(cpu) != 0) return die("run mask");
    FILE *f = fopen(spath, "r");
    if (!f) return die(spath);
    while (nscn < MAX_SCN && (r = fs_scenario_read(f, &scn[nscn], err, sizeof err)) == 1) nscn++;
    fclose(f);
    if (r < 0) {
        fprintf(stderr, "fs_sim: %s: %s\n", spath, err);
        return 1;
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = guard_expired;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGALRM, &sa, NULL) == -1) return die("the guard (SIGALRM)");
    struct sched_param sp = {.sched_priority = FS_PRIO_SIM_STEP};
    if (pthread_setschedparam(pthread_self(), SCHED_RR, &sp) != 0) return die("priority");
    /* no object of an earlier run is left for a loop or an AI to map: they are all made afresh */
    static const char *const kinds[] = {"frame", "obs", "cmd", "ai"};
    (void)shm_unlink("/fs-run");
    for (int v = 0; v < FS_NV; v++)
        for (int j = 0; j < 4; j++) {
            fs_shm_name(name, sizeof name, v, kinds[j]);
            (void)shm_unlink(name);
        }

    struct fs_run_obj *run = fs_shm_create("/fs-run", sizeof *run);
    if (!run) return die("/fs-run");
    run->magic = FS_RUN_MAGIC;
    run->version = FS_OBJ_VERSION;
    run->mode = rt ? FS_MODE_REALTIME : FS_MODE_STEP;
    run->rt_cpu = rt ? cpu : -1;
    if (rt) {
        /* the batch's number, which the loops write into their sample files (-M), and the label of every timing
           that follows (PLAN.md 9.1) */
        run->batch_id = (uint32_t)((uint64_t)fs_now_ns() / 1000u) ^ ((uint32_t)getpid() << 16);
        if (run->batch_id == 0) run->batch_id = 1;
        printf("# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware.\n");
        printf("# realtime-batch %lu\n", (unsigned long)run->batch_id);
        fflush(stdout);
    }
    struct fs_frame_obj *frame[FS_NV] = {0};
    struct fs_obs_obj *obs[FS_NV] = {0};
    const struct fs_cmd_obj *cmd[FS_NV] = {0};
    const struct fs_ai_obj *ai[FS_NV] = {0};
    int loop_co[FS_NV], ai_co[FS_NV], nactive = 0;
    for (int v = 0; v < FS_NV; v++) {
        if (!active[v]) continue;
        nactive++;
        fs_shm_name(name, sizeof name, v, "frame");
        if (!(frame[v] = fs_shm_create(name, sizeof *frame[v]))) return die(name);
        frame[v]->magic = FS_FRAME_MAGIC;
        frame[v]->version = FS_OBJ_VERSION;
        fs_shm_name(name, sizeof name, v, "obs");
        if (!(obs[v] = fs_shm_create(name, sizeof *obs[v]))) return die(name);
        obs[v]->magic = FS_OBS_MAGIC;
        obs[v]->version = FS_OBJ_VERSION;
    }
    struct fs_server srv;
    if (fs_server_attach(&srv, "fs-sim") == -1) return die("fs-sim");
    for (int v = 0; v < FS_NV; v++) {
        if (!active[v]) continue;
        snprintf(name, sizeof name, "fs-loop-%d", v);
        if ((loop_co[v] = fs_name_open(name, 20000)) == -1) return die(name);
        snprintf(name, sizeof name, "fs-ai-%d", v);
        if ((ai_co[v] = fs_name_open(name, 20000)) == -1) return die(name);
        fs_shm_name(name, sizeof name, v, "cmd");
        if (!(cmd[v] = fs_shm_open_ro(name, sizeof *cmd[v], 20000))) return die(name);
        fs_shm_name(name, sizeof name, v, "ai");
        if (!(ai[v] = fs_shm_open_ro(name, sizeof *ai[v], 20000))) return die(name);
        if (cmd[v]->magic != FS_CMD_MAGIC || ai[v]->magic != FS_AI_MAGIC) {
            fprintf(stderr, "fs_sim: vehicle %d's objects have the wrong magic number\n", v);
            return 1;
        }
    }

    /* the fault injector, for the kill scenarios (-K) */
    int fault_co = -1;
    const struct fs_fault_obj *fault = NULL;
    if (kills) {
        if ((fault_co = fs_name_open("fs-fault", 20000)) == -1) return die("fs-fault");
        if (!(fault = fs_shm_open_ro("/fs-fault", sizeof *fault, 20000))) return die("/fs-fault");
        if (fault->magic != FS_FAULT_MAGIC || fault->version != FS_OBJ_VERSION) {
            fprintf(stderr, "fs_sim: /fs-fault has the wrong magic number or version\n");
            return 1;
        }
    }
    uint32_t gen[FS_NV] = {0};
    struct sim_io io = {run, frame, obs, cmd, ai, active, ai_co, &srv, fault, kills};

    int run_no = 0;
    for (int i = 0; i < nscn; i++) {
        const struct fs_scenario *s = &scn[i];
        int want = optind >= argc;
        for (int a = optind; a < argc; a++) {
            char cls[32];
            long seed;
            if (sscanf(argv[a], "%31[^:]:%ld", cls, &seed) == 2 && strcmp(cls, s->cls) == 0 && seed == s->seed) want = 1;
        }
        if (!want) continue;
        if (s->has_kill && !kills) {
            printf("# %s %ld: skipped (the AI's death needs fs_fault and fs_slm: -K)\n", s->cls, s->seed);
            continue;
        }
        /* a new run: its parameters, then START to every loop and AI, and wait until each is ready */
        run_no++;
        memcpy(run->cls, s->cls, sizeof run->cls);
        run->seed = s->seed;
        run->n_ticks = s->n_ticks;
        run->phase = s->phase;
        run->u0[0] = s->u0[0];
        run->u0[1] = s->u0[1];
        run->kappa = s->kappa;
        run->mu = s->mu;
        run->has_kill = s->has_kill;
        run->t_kill = s->t_kill;
        run->t_restart = s->t_restart;
        run->nboxes = s->nboxes;
        memcpy(run->boxes, s->boxes, sizeof run->boxes);
        for (int v = 0; v < FS_NV; v++) run->active[v] = active[v];
        if (rt) {
            for (int v = 0; v < FS_NV; v++) atomic_store_explicit(&run->v_end[v], -1, memory_order_relaxed);
            run->epoch_ns = fs_now_ns() + RT_LEAD_NS;
        }
        atomic_store_explicit(&run->tick, -1, memory_order_relaxed);
        atomic_store_explicit(&run->run, run_no, memory_order_release);
        atomic_store_explicit(&run->state, FS_RUN_ACTIVE, memory_order_release);
        for (int v = 0; v < FS_NV; v++) {
            if (!active[v]) continue;
            if (fs_pulse(ai_co[v], FS_PRIO_AI, FS_PULSE_START, run_no) == -1) return die("pulse");
            if (fs_pulse(loop_co[v], FS_PRIO_PULSE, FS_PULSE_START, run_no) == -1) return die("pulse");
        }
        if (rt && kills && fs_pulse(fault_co, FS_PRIO_PULSE, FS_PULSE_START, run_no) == -1) return die("pulse fs-fault");
        guard("the loops to be ready", -1, -1, run_no);
        for (int got = 0; got < nactive;) {
            int code, value;
            if (fs_server_pulse(&srv, &code, &value) == -1) return die("receive");
            if (code == FS_PULSE_READY) got++;
        }
        guard("the AI to be in the run", -1, -1, run_no);
        for (int v = 0; v < FS_NV; v++) {
            guard_v = v;
            while (active[v] && atomic_load_explicit(&ai[v]->run, memory_order_acquire) != run_no) sched_yield();
        }
        guard_off();
        if (rt) {
            if (rt_run(&io, s, run_no) != 0) return 1;
            continue;
        }
        /* a new run names no reflex (decision 28): foresight's AI sets its header to nothing at START, before it
           says it is in the run, so that nothing of the run before can be adopted in this one */
        if (active[3]) {
            uint64_t hw0 = atomic_load_explicit(&ai[3]->ho.header, memory_order_acquire);
            if (hw0 != 0) {
                fprintf(stderr, "fs_sim: %s %ld: foresight's AI names a reflex at the start of run %d (header %#llx)\n",
                        s->cls, s->seed, run_no, (unsigned long long)hw0);
                return 1;
            }
        }

        struct ai_mirror mir[FS_NV];
        int live[FS_NV], n[FS_NV], nlive = 0;
        uint32_t t_adopted[FS_NV] = {0}, t_rx[FS_NV] = {0};   /* -T: the loop's counts at the tick before */
        for (int v = 0; v < FS_NV; v++) {
            live[v] = active[v];
            nlive += live[v];
            n[v] = 0;
            mir[v].next_cycle = s->phase;
            mir[v].npend = 0;
            mir[v].dead = mir[v].revive = 0;
            mir[v].t_restart = s->t_restart;
            mir[v].released = 0;
            if (active[v]) fs_world_init(&world[v], s);
        }
        /* What S5 and S6 check of every run (PLAN.md 2.4, 3.2, 4.2), read between ticks: in each tick an AI
           publishes exactly the commands its timing releases in that tick (its publication number grows by that
           many: none while it is dead, no backlog published at once after a restart); foresight's AI names each
           reflex in the header in its release tick, never before nor after; an AI pulsed for a tick ends only by
           fs_fault's kill, between ticks. At START every AI set its publication number to 0, and foresight's AI
           its header to nothing (checked above). */
        uint64_t pn_seen[FS_NV], ho_seen = 0;
        int off_timing[FS_NV];
        uint32_t inc_pulsed[FS_NV];
        unsigned rx_early = 0, rx_late = 0, rx_noslot = 0;
        for (int v = 0; v < FS_NV; v++) {
            pn_seen[v] = 0;
            off_timing[v] = 0;
            inc_pulsed[v] = 0;
        }
        int k, k_kill = s->has_kill ? fs_first_tick_at(s->t_kill) : -1, killed = 0;
        /* what S6 checks of a kill run: publications while dead, the first after the restart, foresight's modes
           from the kill to its first reflex after the restart */
        uint64_t last_pn[FS_NV];
        int dead_pubs[FS_NV], first_k[FS_NV], fore_back = 0;
        double first_tobs[FS_NV];
        uint32_t out_modes[6] = {0};
        for (int v = 0; v < FS_NV; v++) {
            last_pn[v] = 0;
            dead_pubs[v] = 0;
            first_k[v] = -1;
            first_tobs[v] = -1.0;
        }
        for (k = 0; k < s->n_ticks && nlive > 0; k++) {
            struct fs_meas m;
            int pulsed[FS_NV] = {0};
            atomic_store_explicit(&run->tick, k, memory_order_release);
            for (int v = 0; v < FS_NV; v++) {
                if (!live[v]) continue;
                fs_world_sense(&world[v], &m);
                struct fs_frame_obj *fr = frame[v];
                struct fs_frame_rec fv;
                memset(&fv, 0, sizeof fv);
                fv.run = run_no;
                fv.tick = k;
                fv.t = m.t;
                fv.fast = m.fast;
                atomic_store_explicit(&fr->seq, fr->seq + 1, memory_order_relaxed);
                atomic_thread_fence(memory_order_release);
                fs_words_store(fr->w, &fv, sizeof fv);
                atomic_store_explicit(&fr->seq, fr->seq + 1, memory_order_release);
                struct fs_obs_entry *e = &obs[v]->e[k % FS_OBS_RING];
                struct fs_obs_rec ov;
                memset(&ov, 0, sizeof ov);
                ov.run = run_no;
                ov.tick = k;
                ov.m = m;
                atomic_store_explicit(&e->seq, e->seq + 1, memory_order_relaxed);
                atomic_thread_fence(memory_order_release);
                fs_words_store(e->w, &ov, sizeof ov);
                atomic_store_explicit(&e->seq, e->seq + 1, memory_order_release);
            }
            /* the kill, between tick k - 1 and tick k: every AI of the run, before any of its work of tick k */
            if (k == k_kill) {
                int mask = 0;
                for (int v = 0; v < FS_NV; v++)
                    if (active[v]) {
                        mask |= 1 << v;
                        gen[v] = ai[v]->incarnation;
                    }
                uint32_t d0 = atomic_load_explicit(&fault->done, memory_order_acquire);
                if (fs_pulse(fault_co, FS_PRIO_PULSE, FS_PULSE_KILL, mask) == -1) return die("pulse fs-fault");
                guard("fs_fault to kill the AIs", -1, k, run_no);
                while (atomic_load_explicit(&fault->done, memory_order_acquire) == d0) sched_yield();
                for (int v = 0; v < FS_NV; v++)
                    if (active[v]) {
                        mir[v].dead = 1;
                        mir[v].npend = 0;
                        last_pn[v] = atomic_load_explicit(&ai[v]->pubno, memory_order_acquire);
                    }
                killed = 1;
            }
            int npulsed = 0;
            for (int v = 0; v < FS_NV; v++) {
                mir[v].released = 0;
                if (!live[v] || !ai_work(&mir[v], k)) continue;
                if (mir[v].revive) {
                    guard("the restarted AI to be back", v, k, run_no);
                    if (revive_ai(v, ai[v], gen[v], run_no, &ai_co[v], 0) == -1) return die("the restarted AI");
                    mir[v].revive = 0;
                }
                inc_pulsed[v] = ai[v]->incarnation;
                if (fs_pulse(ai_co[v], FS_PRIO_AI, FS_PULSE_TICK, k) == -1) return die("pulse");
                pulsed[v] = 1;
                npulsed++;
            }
            /* an AI that ends while it works on its tick (fs_slm is configured to start another: a new incarnation) fails the
               run, said at once, not a wait until the guard's or the test's time limit */
            if (npulsed > 0) guard("the AI to be done with its tick", -1, k, run_no);
            for (int v = 0; v < FS_NV; v++) {
                if (!pulsed[v]) continue;
                guard_v = v;
                while (atomic_load_explicit(&ai[v]->done_tick, memory_order_acquire) != k) {
                    if (ai[v]->incarnation != inc_pulsed[v]) {
                        fprintf(stderr, "fs_sim: the AI of vehicle %d ended during tick %d (incarnation %u, now %u)\n", v,
                                k, inc_pulsed[v], ai[v]->incarnation);
                        return 1;
                    }
                    sched_yield();
                }
            }
            /* every AI waits for its next pulse: its publications in this tick, and foresight's header */
            for (int v = 0; v < FS_NV; v++) {
                if (!active[v]) continue;
                uint64_t pn = atomic_load_explicit(&ai[v]->pubno, memory_order_acquire);
                if (pn - pn_seen[v] != (uint64_t)mir[v].released) off_timing[v]++;
                pn_seen[v] = pn;
            }
            if (active[3]) {
                uint64_t hw = atomic_load_explicit(&ai[3]->ho.header, memory_order_acquire);
                if (hw != ho_seen) {
                    ho_seen = hw;
                    unsigned sl = (unsigned)(hw & 3u);
                    if (sl >= FS_HO_SLOTS) {
                        rx_noslot++;
                    } else if (hw != 0) {
                        fs_ho_slot_get(&ai[3]->ho, (int)sl, &slot_view);
                        int rtk = slot_view.body.release_tick;
                        if (rtk > k) rx_early++;
                        if (rtk < k) rx_late++;
                    }
                }
            }
            if (killed)
                for (int v = 0; v < FS_NV; v++) {
                    if (!active[v]) continue;
                    uint64_t pn = atomic_load_explicit(&ai[v]->pubno, memory_order_acquire);
                    if (pn == last_pn[v]) continue;
                    last_pn[v] = pn;
                    if (mir[v].dead) dead_pubs[v]++;
                    else if (first_k[v] < 0) {
                        first_k[v] = k;
                        first_tobs[v] = ai_pub(ai[v]).cmd.t_obs;
                    }
                }
            for (int v = 0; v < FS_NV; v++)
                if (live[v] && fs_pulse(loop_co[v], FS_PRIO_PULSE, FS_PULSE_TICK, k) == -1) return die("pulse");
            guard("the loops to be done with their tick", -1, k, run_no);
            for (int got = 0; got < nlive;) {
                int code, value;
                if (fs_server_pulse(&srv, &code, &value) == -1) return die("receive");
                if (code == FS_PULSE_DONE) got++;
            }
            if (killed && active[3] && live[3] && !fore_back) {
                const struct fs_cmd_rec c3 = cmd_rec(cmd[3]);
                int md = c3.mode;
                if (md >= 0 && md < 6) out_modes[md]++;
                fore_back = first_k[3] >= 0 && c3.rx_adopted > 0 && ai[3]->rx_published > 0 &&
                            c3.rx_t_obs >= s->t_restart;
            }
            for (int v = 0; v < FS_NV; v++) {
                if (!live[v]) continue;
                const struct fs_cmd_obj *c = cmd[v];
                uint64_t s0 = atomic_load_explicit(&c->seq, memory_order_acquire);
                struct fs_cmd_rec cr;
                fs_words_load(&cr, c->rec, sizeof cr);
                double u[2] = {cr.u[0], cr.u[1]};
                int c_run = cr.run, c_tick = cr.tick;
                atomic_thread_fence(memory_order_acquire);
                if ((s0 & 1) || atomic_load_explicit(&c->seq, memory_order_relaxed) != s0 || c_run != run_no ||
                    c_tick != k) {
                    fprintf(stderr, "fs_sim: no command of vehicle %d for tick %d\n", v, k);
                    return 1;
                }
                us[v][k][0] = u[0];
                us[v][k][1] = u[1];
                if (recording) truth_record(run_no, s, nactive, v, k, 0, c, &t_adopted[v], &t_rx[v], &mir[v]);
                fs_world_step(&world[v], u);
                if (world[v].end) {
                    live[v] = 0;
                    nlive--;
                    n[v] = k + 1;
                    if (recording) truth_record(run_no, s, nactive, v, k + 1, 1, c, &t_adopted[v], &t_rx[v], &mir[v]);
                }
            }
        }
        guard_off();
        for (int v = 0; v < FS_NV; v++) {
            if (!active[v]) continue;
            if (live[v]) n[v] = k;
            if (live[v] && recording)
                truth_record(run_no, s, nactive, v, n[v], 1, cmd[v], &t_adopted[v], &t_rx[v], &mir[v]);
            const struct fs_world *w = &world[v];
            char te[40], im[40], tr[40], ve[40];
            hexf(te, sizeof te, 1, w->end ? w->end_t : (double)n[v] * FS_DT);
            hexf(im, sizeof im, 1, w->end ? w->end_impact : 0.0);
            struct fs_cmd_rec cr = cmd_rec(cmd[v]);
            hexf(tr, sizeof tr, v != 0 && cr.has_trig, cr.first_trig);
            hexf(ve, sizeof ve, 1, w->x[X_VX]);
            printf("%s %ld %s %s %s %s %d %d %s %s %016llx\n", s->cls, s->seed, FS_VEHICLE_NAMES[v],
                   FS_END_NAMES[w->end], te, im, longest(us[v], n[v], -5.0), longest(us[v], n[v], -3.0), tr, ve,
                   (unsigned long long)fs_run_digest(us[v], n[v], w->x));
        }
        /* an AI killed in this run and not yet revived: wait for it and connect again before the next run */
        if (killed) {
            for (int v = 0; v < FS_NV; v++)
                if (active[v] && (mir[v].dead || mir[v].revive)) {
                    guard("the restarted AI to be back after the run", v, -1, run_no);
                    if (revive_ai(v, ai[v], gen[v], run_no, &ai_co[v], 0) == -1) return die("the restarted AI");
                }
            guard_off();
        }
        if (killed) {
            double g = s->phase;
            while (g < s->t_restart) g += FS_P;
            for (int v = 0; v < FS_NV; v++)
                if (active[v])
                    printf("# kill %s %ld %s: killed at tick %d; publications while dead %d; incarnation %u; first publication "
                           "after the restart at tick %d, t_obs %a (the grid's first point at or after the restart time: %a)\n",
                           s->cls, s->seed, FS_VEHICLE_NAMES[v], k_kill, dead_pubs[v], ai[v]->incarnation, first_k[v],
                           first_tobs[v], g);
            if (active[3])
                printf("# kill %s %ld foresight: modes from the kill to the first reflex after the restart %u/%u/%u/%u/%u\n",
                       s->cls, s->seed, out_modes[0], out_modes[1], out_modes[2], out_modes[3], out_modes[5]);
        }
        for (int v = 0; v < FS_NV; v++)
            if (active[v])
                printf("# timing %s %ld %s: ticks whose publications are not the timing's %d\n", s->cls, s->seed,
                       FS_VEHICLE_NAMES[v], off_timing[v]);
        if (active[3])
            printf("# header %s %ld foresight: reflexes named in the header before their release tick %u, after it %u; "
                   "headers naming no slot %u\n",
                   s->cls, s->seed, rx_early, rx_late, rx_noslot);
        if (active[3]) {
            const struct fs_cmd_rec c = cmd_rec(cmd[3]);
            printf("# foresight %s %ld: reflexes published %u adopted %u at-release %u rejected %u; modes %u/%u/%u/%u/%u\n",
                   s->cls, s->seed, ai[3]->rx_published, c.rx_adopted, c.rx_at_release, c.rx_rejected, c.modes[0],
                   c.modes[1], c.modes[2], c.modes[3], c.modes[5]);
        }
        fflush(stdout);
    }
    if (recording) atomic_store_explicit(&truth->over, 1, memory_order_release);
    atomic_store_explicit(&run->state, FS_RUN_EXIT, memory_order_release);
    for (int v = 0; v < FS_NV; v++) {
        if (!active[v]) continue;
        fs_pulse(ai_co[v], FS_PRIO_AI, FS_PULSE_EXIT, 0);
        fs_pulse(loop_co[v], FS_PRIO_PULSE, FS_PULSE_EXIT, 0);
    }
    if (rt) {
        /* real-time mode: each loop writes its samples (-M) and says "done"; 10 s at most */
        if (fs_rt_timer_new(&tm, &srv, FS_PRIO_SIM_STEP, 0) == -1 || fs_rt_timer_arm(&tm, fs_now_ns() + 10000000000LL, 0) == -1)
            return die("timer");
        for (int got = 0; got < nactive;) {
            int code, value;
            if (fs_server_pulse(&srv, &code, &value) == -1) return die("receive");
            if (code == FS_PULSE_DONE) got++;
            if (code == FS_PULSE_TIMER && value == 0) {
                fprintf(stderr, "fs_sim: %d of %d loops said they were done at the end\n", got, nactive);
                return 1;
            }
        }
        if (sim_m) {
            char mpath[600];
            snprintf(mpath, sizeof mpath, "%s/m4-sim.txt", sim_mdir);
            /* a new file of fs_sim's own (never one already there, nor through a link) */
            int mfd = open(mpath, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
            FILE *fp = mfd == -1 ? NULL : fdopen(mfd, "w");
            if (!fp) return die(mpath);
            fprintf(fp, "# fs_sim -R -M: per tick, the run and fs_sim's own work, from its timer pulse's receipt to the frames "
                        "written, in us\n");
            fprintf(fp, "# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware.\n");
            fprintf(fp, "# batch %lu\n", (unsigned long)run->batch_id);
            fprintf(fp, "# clock resolution (decision 35, private): clock_getres %lld ns, smallest step seen %lld ns; %s\n",
                    (long long)clk_res, (long long)clk_step,
                    clk_check == 0 ? "ok" : clk_check == 1 ? "failed (no step seen, or coarser than 100 ns)" : "failed (no answer)");
            for (long i = 0; i < sim_n; i++) fprintf(fp, "%d %d\n", sim_m[i][0], sim_m[i][1]);
            fprintf(fp, "# samples %ld (not kept: %ld)\n", sim_n, sim_drop);
            if (fclose(fp) != 0) return die(mpath);
        }
    }
    return 0;
}
