/*
 * fs_loop: one vehicle's 1 kHz loop (PLAN.md 2.1): the AI alone (vehicle 0), brake-lane (1),
 * brake-ttc-hand (2) or foresight (3). It reads the frame of tick k, adopts a publication of its AI whose
 * release tick has come, and writes the command of tick k. Foresight's loop also adopts the reflex through
 * the handover (handover.h, PLAN.md 3): after the command released in the same tick, as the reference
 * releases them; only a checked private copy is ever used (reflex_tick.h).
 *
 * Step mode (PLAN.md 2.4): each tick starts with fs_sim's pulse and ends with a "done" pulse to fs_sim.
 *
 * Real-time mode (PLAN.md 2.3; the run object's mode, fs_sim -R): the loop has its own periodic timer, a pulse
 * to its own channel every millisecond from T0 + 1 ms (timer_create on CLOCK_MONOTONIC with SIGEV_PULSE, absolute
 * times from the run's epoch): its tick k at T0 + (k + 1) ms, armed for the same time as fs_sim's tick k + 1. It is
 * placed on the run's CPU (/fs-run rt_cpu, with fs_sim and the AIs' main threads) at a priority above fs_sim's, so
 * that it is meant to write command k before fs_sim applies it from k to k + 1; at each START it records the first
 * pulse and the period it armed (rt_arm_first_ns, rt_arm_period_ns). At each pulse it reads the frame fs_sim has written: if it is a tick it
 * has not done yet, it does that tick, exactly as in step mode, and writes its command; it never waits for fs_sim,
 * and sends it nothing within the run. A tick whose frame it never saw (fs_sim had written the next one by then) is
 * counted (rt_skipped), and so is a tick k done at an earlier pulse than its own (its n-th pulse of the run with
 * n <= k: rt_early, information only; it can happen only after a skip). After each tick, once its command is
 * written (outside the tick as M1 times it), it records the CPU it is on (rt_cpus; PLAN.md 2.1).
 * It counts, in its object, what M4 reports (PLAN.md 8, decision 23): every publication
 * adopted after its release tick, with what the loop did from the release tick to the adoption (its ticks by
 * mode, of them with the AI late, with a valid reflex in use, and the ticks it did not run). The run of its
 * vehicle ends when fs_sim says so (the run object's v_end and ended): the loop then says its counts are final
 * (rt_final) and stops its timer. In the tick: no allocation and no system call apart from receiving the pulse
 * (PLAN.md 2.1); its memory is locked and touched at start.
 *
 * With -M DIR (real-time mode only), M1 and M2 (PLAN.md 8) are also recorded. Before measuring, the clock's
 * resolution is checked (decision 35; ipc.h fs_clock_check), and the result goes only into the samples file. The
 * clock (CLOCK_MONOTONIC) is read
 * when the timer's pulse has been received and when the command has been written (M1, the loop's own time per
 * tick; adoption ticks marked), and at the end of each adoption (M2, from the AI's publication, whose time the AI
 * writes with it, to the end of the adoption). Those clock reads are the measurement's own: they are made only
 * with -M. The samples go into preallocated memory and are written to DIR/m4-v<K>.txt when fs_sim ends the
 * batch; the loop then says "done" to fs_sim.
 *
 *   fs_loop -v K [-M DIR]
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "handover.h"
#include "ipc.h"
#include "privilege.h"
#include "reflex_tick.h"
#include "rules.h"
#include "fs_sched.h"
#include "shm.h"

/* real-time mode: the loop's tick k at T0 + (k + 1) ms (PLAN.md 2.3) */
#define LOOP_SLOT_NS 1000000

static int v = -1;
static struct fs_rule rule;
static double logs[4][FS_MAX_TICKS];
static struct fs_fore fore;            /* foresight's loop state (reflex_tick.h) */
static struct fs_ho_reader rd;         /* foresight's handover: the private copies of the reflex */
static struct fs_hold hold;
static struct fs_scenario scn;
static const struct fs_run_obj *run;
static const struct fs_frame_obj *frame;
static struct fs_cmd_obj *me;
static struct fs_cmd_rec cr;           /* the loop's command record, kept here and copied whole into me->rec */
static const struct fs_ai_obj *ai;
static int run_no;
static uint64_t seen;                  /* the last command publication adopted in this run */
static uint64_t rx_last;               /* foresight: the last reflex publication dealt with in this run (0: none) */
static int has_kill, k_kill;           /* the run's kill: its tick, and the restart time */
static double t_restart;

/* M4: what the loop did at each tick of the run (TI_RAN; the mode in bits 0 to 2; the AI late; a valid reflex
   in use): read back for a late publication's description */
#define TI_MODE FS_TI_MODE
#define TI_AI_LATE FS_TI_AI_LATE
#define TI_RX_VALID FS_TI_RX_VALID
#define TI_RAN FS_TI_RAN
static unsigned ti_rx;                 /* this tick's reflex adoption (FS_TI_RX_ADOPT, FS_TI_RX_ATREL) */
static unsigned char tinfo[FS_MAX_TICKS];

/* M1 and M2 (-M): the samples of the batch, in memory allocated and touched at start */
#define M1_MAX 700000
#define M2_MAX 40000
struct m1_sample {
    uint32_t ns;                       /* from the pulse's receipt to the command written */
    int32_t tick;
    uint16_t run;
    uint8_t adopted;                   /* 1 a command adopted in the tick, 2 a reflex, 3 both */
    uint8_t pad;
};
struct m2_sample {
    int64_t ns;                        /* from the AI's publication to the end of the adoption */
    int32_t tick;
    uint16_t run;
    uint8_t kind;                      /* 'c' a command, 'r' a reflex */
    uint8_t at_release;                /* adopted in its release tick */
};
static const char *mdir;
static uint32_t batch_id;              /* the batch's number (/fs-run), written into the sample file */
static struct m1_sample *m1;
static struct m2_sample *m2;
static long n1, n2, drop1, drop2;
static int64_t clk_res, clk_step;      /* -M: the clock's resolution (clock_getres) and the smallest step seen, ns */
static int clk_check = -2;             /* -M: fs_clock_check()'s result: 0 ok, 1 failed, -1 no answer */

static int die(const char *what)
{
    fprintf(stderr, "fs_loop: %s: %s\n", what, strerror(errno));
    return 1;
}

/* A publication adopted at tick a after its release tick r: described in the object (its room holds every
   publication a run can have; late_more counts any beyond it, which S4 requires to be 0) */
static void late(int kind, int r, int a)
{
    uint32_t *nl = kind == FS_LATE_REFLEX ? &me->nlate_rx : &me->nlate_cmd;
    struct fs_late *room = kind == FS_LATE_REFLEX ? me->late_rx : me->late_cmd;
    if (*nl >= FS_LATE_MAX) {
        me->late_more++;
        return;
    }
    struct fs_late L;
    memset(&L, 0, sizeof L);
    L.kind = kind;
    L.release_tick = r;
    L.adopt_tick = a;
    fs_late_fill(tinfo, r, a, &L);
    room[(*nl)++] = L;
}

static void m2_add(int k, int64_t ns, int kind, int at_release)
{
    if (n2 >= M2_MAX) {
        drop2++;
        return;
    }
    m2[n2++] = (struct m2_sample){ns, k, (uint16_t)run_no, (uint8_t)kind, (uint8_t)at_release};
}

/* The command record into the loop's object, under its sequence word: odd, the words (relaxed atomic stores),
   even with a release store (seqword.h, PLAN.md decision 68) */
static void cmd_write(void)
{
    atomic_store_explicit(&me->seq, atomic_load_explicit(&me->seq, memory_order_relaxed) + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    fs_words_store(me->rec, &cr, sizeof cr);
    atomic_store_explicit(&me->seq, atomic_load_explicit(&me->seq, memory_order_relaxed) + 1, memory_order_release);
}

/* The tick of frame k (fast signals f): adoption, the vehicle's command, the object. t_pulse: the clock when the
   pulse was received (-M in real-time mode), else 0. */
static void tick(int k, const struct fs_fast *f, int64_t t_pulse)
{
    double t = fs_tick_time(k), u[2];
    int adopted = 0;
    /* a publication whose release tick has come is adopted: the command, read under its sequence word */
    uint64_t pn = atomic_load_explicit(&ai->pubno, memory_order_acquire);
    if (pn != seen && atomic_load_explicit(&ai->run, memory_order_acquire) == run_no) {
        uint64_t q0 = atomic_load_explicit(&ai->pub_seq, memory_order_acquire);
        struct fs_ai_pub p;
        fs_words_load(&p, ai->pub, sizeof p);
        atomic_thread_fence(memory_order_acquire);
        if (!(q0 & 1) && atomic_load_explicit(&ai->pub_seq, memory_order_relaxed) == q0 && p.pubno > seen &&
            p.release_tick <= k) {
            if (p.pubno > seen + 1) me->cmd_skipped += (uint32_t)(p.pubno - seen - 1);
            seen = p.pubno;
            /* a command that is not usable (fs_cmd_ok, decision 61) is read once, and counts as no command */
            if (fs_hold_adopt(&hold, t, &p.cmd)) {
                me->adopted++;
                if (p.release_tick == k) me->cmd_at_release++;
                else late(FS_LATE_COMMAND, p.release_tick, k);
                if (has_kill && p.release_tick >= k_kill && p.cmd.t_obs < t_restart) me->dead_adopted++;
                adopted |= 1;
                if (t_pulse != 0 && p.pub_ns != 0) m2_add(k, fs_now_ns() - p.pub_ns, 'c', p.release_tick == k);
            }
        }
    }
    int mode = 0;
    if (v == 3) {
        /* the reflex released in this tick, after the command (PLAN.md 3.2): a checked private copy */
        if (atomic_load_explicit(&ai->run, memory_order_acquire) == run_no) {
            const struct fs_reflex *R;
            int r = fs_ho_poll(&rd, &ai->ho, k, t, &R);
            if (r == FS_HO_ADOPTED || r == FS_HO_REJECTED) {
                uint64_t no = rd.seen >> 2;
                /* the reflexes never seen before this one; for the run's first, from the run's first number */
                if (rx_last != 0 && no > rx_last + 1) me->rx_skipped += (uint32_t)(no - rx_last - 1);
                else if (rx_last == 0 && ai->rx_first != 0 && no > ai->rx_first)
                    me->rx_skipped += (uint32_t)(no - ai->rx_first);
                rx_last = no;
            }
            if (r == FS_HO_ADOPTED) {
                fs_fore_adopt(&fore, R);
                const struct fs_ho_body *b = &rd.copy[rd.cur].body;
                if (b->release_tick != k) late(FS_LATE_REFLEX, b->release_tick, k);
                ti_rx = FS_TI_RX_ADOPT | (b->release_tick == k ? FS_TI_RX_ATREL : 0u);
                if (has_kill && b->release_tick >= k_kill && b->rx.t_obs < t_restart) me->dead_adopted++;
                adopted |= 2;
                if (t_pulse != 0 && ai->rx_pub_no == b->pubno && ai->rx_pub_ns != 0)
                    m2_add(k, fs_now_ns() - ai->rx_pub_ns, 'r', b->release_tick == k);
            }
        }
        mode = fs_fore_fast(&fore, &hold, t, f, u);
    } else if (v == 0) {
        fs_normal_fast(&hold, t, f, u);
    } else {
        fs_rule_fast(&rule, &hold, t, f, u);
    }
    /* foresight's AI reads the held command of the tick before its cycle from the ring (real-time mode) */
    struct fs_hold_ent *h = &me->hold_ring[k % FS_HOLD_RING];
    struct fs_hold_rec hr;
    memset(&hr, 0, sizeof hr);
    hr.run = run_no;
    hr.tick = k;
    hr.cmd[0] = hold.cmd[0];
    hr.cmd[1] = hold.cmd[1];
    uint64_t hq = atomic_load_explicit(&h->seq, memory_order_relaxed);
    atomic_store_explicit(&h->seq, hq + 1u + (hq & 1u), memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    fs_words_store(h->w, &hr, sizeof hr);
    atomic_store_explicit(&h->seq, hq + 2u + (hq & 1u), memory_order_release);

    cr.run = run_no;
    cr.tick = k;
    cr.u[0] = u[0];
    cr.u[1] = u[1];
    cr.held = hold.meas;
    cr.has_held = hold.has_meas;
    cr.last_out_t = hold.last_out_t;
    cr.braking = (v == 1 || v == 2) && rule.has_trig;
    cr.has_trig = (v == 1 || v == 2) && rule.has_first_trig;
    cr.first_trig = rule.first_trig;
    cr.hold_cmd[0] = hold.cmd[0];
    cr.hold_cmd[1] = hold.cmd[1];
    if (v == 3) {
        cr.mode = mode;
        if (mode >= 0 && mode < 6) cr.modes[mode]++;
        cr.rx_adopted = (uint32_t)rd.adopted;
        cr.rx_at_release = (uint32_t)rd.at_release;
        uint64_t rej = 0;
        for (int i = 0; i < FS_HO_R_COUNT; i++) rej += rd.rejected[i];
        cr.rx_rejected = (uint32_t)rej;
        cr.rx_last_reject = rd.last_reject;
        cr.rx_t_obs = rd.has ? rd.copy[rd.cur].body.rx.t_obs : -1.0;
        cr.rx_model = rd.has ? rd.copy[rd.cur].body.rx.has_model : -1;
    }
    cmd_write();
    int64_t t_done = t_pulse != 0 ? fs_now_ns() : 0;   /* M1: the command is written */

    /* M4: what the loop did in this tick (read only: the command is written) */
    unsigned c = TI_RAN;
    if (v == 3) {
        c |= (unsigned)mode & TI_MODE;
        if (hold.cmd_obs_t >= 0.0 && t - hold.last_out_t > FS_P + 0.05) c |= TI_AI_LATE;   /* reflex_tick.c's */
        if (fore.R && !(t > fore.R->t_obs + FS_T_VALID)) c |= TI_RX_VALID;
    } else {
        int silent = fs_hold_silent(&hold, t);
        c |= (v != 0 && rule.has_trig) ? 2u : silent ? 5u : 0u;
        if (silent) c |= TI_AI_LATE;
    }
    c |= ti_rx;
    ti_rx = 0;
    if (k >= 0 && k < FS_MAX_TICKS) me->rt_tinfo[k] = tinfo[k] = (unsigned char)c;

    if (t_pulse != 0) {
        if (n1 < M1_MAX) {
            int64_t d = t_done - t_pulse;
            m1[n1++] = (struct m1_sample){d > 0xffffffffLL ? 0xffffffffu : (uint32_t)d, k, (uint16_t)run_no,
                                          (uint8_t)adopted, 0};
        } else {
            drop1++;
        }
    }
}

/* -M: the samples of the batch to DIR/m4-v<K>.txt. 0, or -1. */
static int write_samples(void)
{
    char path[512];
    snprintf(path, sizeof path, "%s/m4-v%d.txt", mdir, v);
    /* a new file of the loop's own (never one already there, nor through a link) */
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    FILE *fp = fd == -1 ? NULL : fdopen(fd, "w");
    if (!fp) return -1;
    fprintf(fp, "# fs_loop -v %d: M1 and M2 raw samples (PLAN.md 8), CLOCK_MONOTONIC, in ns\n", v);
    fprintf(fp, "# batch %lu\n", (unsigned long)batch_id);
    fprintf(fp, "# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware.\n");
    fprintf(fp, "# clock resolution (decision 35, private): clock_getres %lld ns, smallest step seen %lld ns; %s\n",
            (long long)clk_res, (long long)clk_step,
            clk_check == 0 ? "ok" : clk_check == 1 ? "failed (no step seen, or coarser than 100 ns)" : "failed (no answer)");
    fprintf(fp, "# 'r RUN' starts a run; 't TICK' gives the tick of the next line when it is not the one after the line"
                " before (the first of a run: 0)\n");
    fprintf(fp, "# M1, one line per tick: 'NS' or 'NS A', from the timer pulse's receipt to the command written; A: 1 a"
                " command adopted in the tick, 2 a reflex, 3 both\n");
    fprintf(fp, "# M2, after its tick's M1 line: 'm2 NS c|r R', from the AI's publication to the end of the adoption;"
                " R: 1 if adopted in its release tick\n");
    long j = 0;
    int cur_run = -1, prev = -1;
    for (long i = 0; i < n1; i++) {
        const struct m1_sample *s = &m1[i];
        if (s->run != cur_run) {
            cur_run = s->run;
            prev = -1;
            fprintf(fp, "r %d\n", cur_run);
        }
        if (s->tick != prev + 1) fprintf(fp, "t %d\n", (int)s->tick);
        prev = s->tick;
        if (s->adopted) fprintf(fp, "%lu %d\n", (unsigned long)s->ns, s->adopted);
        else fprintf(fp, "%lu\n", (unsigned long)s->ns);
        while (j < n2 && m2[j].run == s->run && m2[j].tick == s->tick) {
            fprintf(fp, "m2 %lld %c %d\n", (long long)m2[j].ns, m2[j].kind, m2[j].at_release);
            j++;
        }
    }
    /* M2 samples without an M1 line (M1's room was full): each with its run and tick */
    if (j < n2) fprintf(fp, "# M2 samples of ticks whose M1 sample was not kept\n");
    for (; j < n2; j++) {
        if (m2[j].run != cur_run) {
            cur_run = m2[j].run;
            fprintf(fp, "r %d\n", cur_run);
        }
        fprintf(fp, "t %d\nm2 %lld %c %d\n", (int)m2[j].tick, (long long)m2[j].ns, m2[j].kind, m2[j].at_release);
    }
    fprintf(fp, "# m1 samples %ld (not kept: %ld); m2 samples %ld (not kept: %ld)\n", n1, drop1, n2, drop2);
    return fclose(fp) == 0 ? 0 : -1;
}

int main(int argc, char **argv)
{
    char name[64];
    int opt;
    while ((opt = getopt(argc, argv, "v:M:")) != -1) {
        if (opt == 'v') v = atoi(optarg);
        if (opt == 'M') mdir = optarg;
    }
    if (v < 0 || v >= FS_NV) {
        fprintf(stderr, "usage: fs_loop -v K (0 to %d) [-M DIR]\n", FS_NV - 1);
        return 2;
    }
    /* not root from here on (PLAN.md 5.1; privilege.h) */
    if (fs_not_root(FS_WHO_LOOP) != 0) return 1;
    struct sched_param sp = {.sched_priority = FS_PRIO_LOOP};
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) != 0) return die("priority");
    /* the tick allocates nothing and touches no new page (PLAN.md 2.1) */
    memset(&rule, 0, sizeof rule);
    memset(logs, 0, sizeof logs);
    memset(&fore, 0, sizeof fore);
    memset(tinfo, 0, sizeof tinfo);
    fs_ho_reader_init(&rd);
    if (mdir) {
        if (!(m1 = malloc(sizeof *m1 * M1_MAX)) || !(m2 = malloc(sizeof *m2 * M2_MAX))) return die("malloc");
        memset(m1, 0, sizeof *m1 * M1_MAX);
        memset(m2, 0, sizeof *m2 * M2_MAX);
        /* the clock's resolution, before measuring (decision 35): into the samples file only */
        clk_check = fs_clock_check(&clk_res, &clk_step, 10000);
    }
    if (mlockall(MCL_CURRENT | MCL_FUTURE) == -1) return die("mlockall");

    run = fs_shm_open_ro("/fs-run", sizeof *run, 20000);
    if (!run) return die("/fs-run");
    if (run->magic != FS_RUN_MAGIC || run->version != FS_OBJ_VERSION) {
        fprintf(stderr, "fs_loop: /fs-run has the wrong magic number or version\n");
        return 1;
    }
    fs_shm_name(name, sizeof name, v, "frame");
    frame = fs_shm_open_ro(name, sizeof *frame, 20000);
    if (!frame) return die(name);
    fs_shm_name(name, sizeof name, v, "cmd");
    me = fs_shm_create(name, sizeof *me);
    if (!me) return die(name);
    me->magic = FS_CMD_MAGIC;
    me->version = FS_OBJ_VERSION;
    struct fs_server srv;
    snprintf(name, sizeof name, "fs-loop-%d", v);
    if (fs_server_attach(&srv, name) == -1) return die(name);
    fs_shm_name(name, sizeof name, v, "ai");
    ai = fs_shm_open_ro(name, sizeof *ai, 20000);
    if (!ai) return die(name);
    int sim = fs_name_open("fs-sim", 20000);
    if (sim == -1) return die("fs-sim");

    /* real-time mode: the timer (one per run), the last tick done, the run over for this loop */
    struct fs_rt_timer tm = {.self = -1};
    int rt = 0, rt_any = 0, rt_over = 0, last_k = -1, pinned = -1;
    memset(&scn, 0, sizeof scn);
    memset(&hold, 0, sizeof hold);
    for (;;) {
        int code, value;
        if (fs_server_pulse(&srv, &code, &value) == -1) return die("receive");
        if (code == FS_PULSE_TIMER) {
            if (!rt || rt_over || value != run_no) continue;
            int64_t t_pulse = mdir ? fs_now_ns() : 0;
            if (atomic_load_explicit(&run->ended, memory_order_acquire) == run_no ||
                atomic_load_explicit(&run->v_end[v], memory_order_acquire) >= 0) {
                /* the run is over for this vehicle: the counts are final; the timer stops */
                rt_over = 1;
                atomic_store_explicit(&me->rt_final, run_no, memory_order_release);
                fs_rt_timer_arm(&tm, 0, 0);
                continue;
            }
            me->rt_pulses++;
            uint64_t s0 = atomic_load_explicit(&frame->seq, memory_order_acquire);
            struct fs_frame_rec fv;
            fs_words_load(&fv, frame->w, sizeof fv);
            struct fs_fast f = fv.fast;
            int f_run = fv.run, f_tick = fv.tick;
            atomic_thread_fence(memory_order_acquire);
            if ((s0 & 1) || atomic_load_explicit(&frame->seq, memory_order_relaxed) != s0 || f_run != run_no ||
                f_tick <= last_k) {
                me->rt_nonew++;    /* nothing new yet: fs_sim is writing it, or has not come to it */
                continue;
            }
            if (f_tick > last_k + 1) me->rt_skipped += (uint32_t)(f_tick - last_k - 1);
            /* tick k's own pulse is the (k + 1)-th of the run: done at the n-th with n <= k, an earlier one (it found
               fs_sim's frame k already written then; it counts pulses, not time) */
            if ((uint32_t)f_tick >= me->rt_pulses) me->rt_early++;
            me->rt_ticks++;
            tick(f_tick, &f, t_pulse);
            last_k = f_tick;
            me->rt_cpus |= fs_cpu_bit();
            continue;
        }
        if (code == FS_PULSE_EXIT) {
            if (!rt_any) return 0;
            /* real-time mode: the samples, then "done" to fs_sim, which waits for it before it ends */
            int rc = 0;
            if (mdir && write_samples() != 0) {
                fprintf(stderr, "fs_loop %d: %s/m4-v%d.txt: %s\n", v, mdir, v, strerror(errno));
                rc = 1;
            }
            fs_pulse(sim, FS_PRIO_SIM_STEP, FS_PULSE_DONE, v);
            return rc;
        }
        if (code == FS_PULSE_START) {
            run_no = value;
            /* the held command's start: the scenario's u0 and road (Driver.__init__, Normal2.__init__), and the AI's
               first cycle (its phase), from which foresight's loop counts the AI late before its first command
               (hold.h, decision 62) */
            scn.u0[0] = run->u0[0];
            scn.u0[1] = run->u0[1];
            scn.kappa = run->kappa;
            scn.mu = run->mu;
            scn.phase = run->phase;
            fs_hold_init(&hold, &scn);
            if (v == 1 || v == 2)
                fs_rule_init(&rule, v == 1 ? FS_RULE_LANE : FS_RULE_TTC_HAND, run->n_ticks, logs[0], logs[1],
                             logs[2], logs[3]);
            if (v == 3) {
                fs_fore_init(&fore, run->n_ticks, logs[0], logs[1]);
                fs_ho_reader_init(&rd);
            }
            seen = 0;
            rx_last = 0;
            has_kill = run->has_kill;
            k_kill = has_kill ? fs_first_tick_at(run->t_kill) : 0;
            t_restart = run->t_restart;
            memset(tinfo, 0, sizeof tinfo);
            memset(me->rt_tinfo, 0, sizeof me->rt_tinfo);
            ti_rx = 0;
            cr.run = run_no;
            cr.tick = -1;
            cr.has_trig = 0;
            cr.hold_cmd[0] = hold.cmd[0];
            cr.hold_cmd[1] = hold.cmd[1];
            cr.mode = 0;
            memset(cr.modes, 0, sizeof cr.modes);
            cr.rx_adopted = cr.rx_at_release = cr.rx_rejected = 0;
            cr.rx_last_reject = -1;
            cr.rx_t_obs = -1.0;
            /* the counts outside the record: fs_sim reads them only after the loop's "done" for a tick (step
               mode) or once the loop has finished the run (real-time mode, rt_final) */
            me->adopted = 0;
            me->cmd_at_release = me->cmd_skipped = me->rx_skipped = me->dead_adopted = 0;
            me->rt_ticks = me->rt_skipped = me->nlate_cmd = me->nlate_rx = me->late_more = 0;
            batch_id = run->batch_id;
            me->rt_pulses = me->rt_nonew = me->rt_early = me->rt_cpus = 0;
            cmd_write();
            /* real-time mode: a timer for this run, every millisecond from T0 + 1 ms, as armed recorded (PLAN.md 2.3);
               the loop on the run's CPU */
            me->rt_arm_first_ns = me->rt_arm_period_ns = FS_ARM_NONE;
            rt = run->mode == FS_MODE_REALTIME;
            rt_over = 0;
            last_k = -1;
            if (tm.has && fs_rt_timer_arm(&tm, 0, 0) == -1) return die("timer_settime");
            if (rt) {
                rt_any = 1;
                if (pinned != run->rt_cpu) {
                    if (fs_run_on_cpu(run->rt_cpu) != 0) return die("run mask");
                    pinned = run->rt_cpu;
                }
                if (fs_rt_timer_new(&tm, &srv, FS_PRIO_LOOP, run_no) == -1) return die("timer_create");
                int64_t first_ns = run->epoch_ns + LOOP_SLOT_NS, period_ns = 1000000;
                me->rt_arm_first_ns = first_ns - run->epoch_ns;
                me->rt_arm_period_ns = period_ns;
                if (fs_rt_timer_arm(&tm, first_ns, period_ns) == -1) return die("timer_settime");
            }
            me->rt_pin = pinned;
            if (fs_pulse(sim, FS_PRIO_SIM_STEP, FS_PULSE_READY, v) == -1) return die("pulse");
            continue;
        }
        if (code != FS_PULSE_TICK || run_no == 0 || rt) continue;
        int k = value;
        uint64_t s0 = atomic_load_explicit(&frame->seq, memory_order_acquire);
        struct fs_frame_rec fv;
        fs_words_load(&fv, frame->w, sizeof fv);
        struct fs_fast f = fv.fast;
        int f_run = fv.run, f_tick = fv.tick;
        atomic_thread_fence(memory_order_acquire);
        if ((s0 & 1) || atomic_load_explicit(&frame->seq, memory_order_relaxed) != s0 || f_run != run_no ||
            f_tick != k) {
            fprintf(stderr, "fs_loop %d: no frame for tick %d\n", v, k);
            return 1;
        }
        tick(k, &f, 0);
        if (fs_pulse(sim, FS_PRIO_SIM_STEP, FS_PULSE_DONE, v) == -1) return die("pulse");
    }
}
