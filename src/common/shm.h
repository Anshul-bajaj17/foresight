/*
 * The shared objects between the processes (PLAN.md 2.2): each is created and written by one process
 * and mapped read-only by the others. All are fixed-size structures of this header; each starts with a
 * magic number and a version, which every reader checks.
 *
 *   /fs-run          fs_sim     the run: mode, scenario, the AI's timing, the run's number and tick
 *   /fs-v<k>-frame   fs_sim     vehicle k's fast signals of the present tick
 *   /fs-v<k>-obs     fs_sim     vehicle k's observations (the AI's slow perception), the last 256 ticks
 *   /fs-v<k>-cmd     loop k     vehicle k's command of the present tick, its held AI command, counters, and
 *                               the held command of the last 256 ticks
 *   /fs-v<k>-ai      AI k       vehicle k's AI's publications
 *   /fs-truth        fs_sim     step mode, recording (-T): what the viewer's stream needs, for fs_rec only (truth.h)
 *   /fs-rec          fs_rec     the truth object's records fs_rec has taken (truth.h)
 *
 * (Flat names, one slash only: POSIX leaves names with further slashes to the implementation; PLAN.md 2.2.)
 *
 * A record that a reader may read while it is written carries a sequence word: odd while the writer
 * writes, even when the record is complete; the reader copies the record and keeps the copy only if the
 * word was even and unchanged across the copy. The record's data are 64-bit atomic words, written and read
 * only with relaxed atomic stores and loads (seqword.h, PLAN.md decision 68): each record has a plain structure
 * (struct fs_frame_rec, fs_obs_rec, fs_hold_rec, fs_cmd_rec, fs_ai_pub) that the writer fills in its own memory
 * and the reader copies into its own.
 *
 * In step mode (PLAN.md 2.4) every tick goes: fs_sim writes the frames and observations of tick k;
 * pulses each AI that has work in tick k and waits until its object says it is done with tick k; pulses
 * each loop and waits for its "done" pulse; reads the commands of tick k and steps the worlds.
 *
 * In real-time mode (PLAN.md 2.3; fs_sim -R) nobody waits for anybody within a run: each process has its own
 * timer pulse (FS_PULSE_TIMER) at absolute times from the run's epoch (/fs-run epoch_ns, CLOCK_MONOTONIC of
 * tick 0). Slot j is T0 + j ms: in it the loop does its tick j - 1 (the loop's tick k at T0 + (k + 1) ms), fs_sim
 * its tick j (it applies command j - 1 and writes the frames of tick j), and each AI with work in tick j its
 * work (its publications released at j, then its cycle on the observation of tick j). The three are armed for
 * the same time, and fs_sim, the loops and each AI's main thread are placed on one CPU (/fs-run rt_cpu) with
 * priorities loop 60 > fs_sim 55 > AI 20, so that the loop is meant to write command j - 1 before fs_sim applies it
 * and writes frame j, and the AI to come last and read it. fs_fault's kill is armed for T0 + the kill's tick
 * - 100 us, before the AIs' slot of that tick. Each records the times it armed (rt_arm_*, rt_slot_*), and what
 * each found missing, late or not yet written is counted in its own object (the loop's and the AI's); fs_sim
 * prints it after the run (M4, PLAN.md 8), with the CPUs each of those threads ran on. So that a late reader still
 * finds what it needs, the observations and the loop's held command are kept for 256 ticks: an AI late by up to
 * two cycles computes what it would have computed on time.
 */
#ifndef FS_SHM_H
#define FS_SHM_H

#include <stdatomic.h>
#include <stdint.h>
#include <sys/types.h>

#include "fs_const.h"
#include "handover.h"
#include "hold.h"
#include "seqword.h"
#include "vehicle.h"
#include "world.h"

#define FS_OBJ_VERSION 6u        /* 6: the records as atomic words, PLAN.md decision 68 */
#define FS_RUN_MAGIC 0x46535255u       /* "FSRU" */
#define FS_FRAME_MAGIC 0x46534652u     /* "FSFR" */
#define FS_OBS_MAGIC 0x46534f42u       /* "FSOB" */
#define FS_CMD_MAGIC 0x4653434du       /* "FSCM" */
#define FS_AI_MAGIC 0x46534149u        /* "FSAI" */
#define FS_FAULT_MAGIC 0x46534654u     /* "FSFT" */

#define FS_NV 4                        /* vehicles: 0 normal, 1 brake-lane, 2 brake-ttc-hand, 3 foresight */
#define FS_OBS_RING 256                /* an AI late by up to 2 cycles still finds its observation */
#define FS_HOLD_RING 256               /* the loop's held command of the last 256 ticks (real-time mode) */
/* late publications described one by one, per run, vehicle and kind: room for every publication a run can have
   (one per 100 ms cycle of FS_MAX_TICKS, and the restart's), so none is ever left undescribed */
#define FS_LATE_MAX (FS_MAX_TICKS / 100 + 4)

/* priorities (PLAN.md 2.1); in step mode fs_sim runs below every process it waits for */
#define FS_PRIO_LOOP 60
#define FS_PRIO_SIM 55
#define FS_PRIO_AI 20
#define FS_PRIO_SIM_STEP 10
#define FS_PRIO_FAULT 58
/* The top of the priority range our image asks for a process without the PRIORITY ability (scripts/image.sh: procnto
   -P 21; PLAN.md 5.1, decision 32). Above it: fs_sim's 55 and the loops' 60, each kept as PRIORITY for that
   priority alone (privilege.h), and fs_fault's 58, which our fs_slm configuration asks for (it never sets a priority). */
#define FS_PRIO_UNPRIV_MAX 20
/* The priority of every pulse one of our processes sends to another's channel, and of fs_fault's timer's: in that
   range, so that, as our design expects, no pulse of ours rests on a PRIORITY ability, of its sender or of its receiver. The design does not
   use a pulse's priority to set its receiver's: every channel of ours is made with _NTO_CHF_FIXED_PRIORITY (ipc.c),
   and each process sets its own (above). fs_sim's, the loops' and the AIs' timers pulse their own channels at their
   own priorities (fs_rt_timer_new), which their PRIORITY subranges or that range cover. */
#define FS_PRIO_PULSE FS_PRIO_UNPRIV_MAX
_Static_assert(FS_PRIO_AI <= FS_PRIO_UNPRIV_MAX && FS_PRIO_SIM_STEP <= FS_PRIO_UNPRIV_MAX,
               "the AI and fs_sim in step mode keep no PRIORITY ability (privilege.h)");
_Static_assert(FS_PRIO_PULSE <= FS_PRIO_UNPRIV_MAX, "a pulse between our processes is within the range of a process without PRIORITY");

/* real-time mode: the CPU fs_sim, the loops and each AI's main thread run on unless fs_sim -C says another (PLAN.md
   2.1); the AI's fit is meant to run on threads free on every CPU */
#define FS_RT_CPU 1
/* M4 (decision 35): the clock's resolution (clock_getres(), and the smallest step seen between two reads) must be
   this fine or finer (the precision M1 and M2 are reported to, 0.1 us), or no per-tick time below 10 us is
   printed (tools/m4_report.py) */
#define FS_CLOCK_RES_MAX_NS 100
/* real-time mode: a time not armed in the records of the times armed (rt_arm_*: fs_sim prints "none") */
#define FS_ARM_NONE INT64_MIN

enum { FS_MODE_STEP = 1, FS_MODE_REALTIME = 2 };
enum { FS_RUN_IDLE = 0, FS_RUN_ACTIVE = 1, FS_RUN_EXIT = 2 };

/* the pulses' codes (on top of _PULSE_CODE_MINAVAIL) and what their value carries */
enum {
    FS_PULSE_START = 1,    /* sim -> loops, AIs: a new run (value: the run's number) */
    FS_PULSE_TICK = 2,     /* sim -> loops, AIs: do tick k (value: k) */
    FS_PULSE_EXIT = 3,     /* sim -> loops, AIs: end */
    FS_PULSE_READY = 4,    /* loop -> sim: ready for the run (value: the vehicle's number) */
    FS_PULSE_DONE = 5,     /* loop -> sim: command of the tick written (value: the vehicle's number) */
    FS_PULSE_KILL = 6,     /* sim -> fault (step mode): kill the AIs now (value: a mask of vehicles, bit v) */
    FS_PULSE_STOP = 7,     /* sim -> fault: stop the AIs (SIGSTOP; the stall test) (value: the mask) */
    FS_PULSE_CONT = 8,     /* sim -> fault: let them go on (SIGCONT) (value: the mask) */
    FS_PULSE_TIMER = 9,    /* real-time mode: a process's own timer, to its own channel (value: the run's number) */
};

struct fs_run_obj {
    uint32_t magic, version;
    uint32_t mode;                     /* FS_MODE_STEP or FS_MODE_REALTIME */
    _Atomic uint32_t state;            /* FS_RUN_IDLE, FS_RUN_ACTIVE, FS_RUN_EXIT */
    _Atomic int32_t run;               /* the run's number, from 1 */
    _Atomic int32_t tick;              /* step mode: the tick being done */
    int32_t active[FS_NV];             /* which vehicles take part */
    char cls[16];
    int64_t seed;
    int32_t n_ticks;
    double phase;
    double u0[2];                      /* the held command before the AI's first */
    double kappa, mu;                  /* the road, before the AI's first command */
    int32_t has_kill;
    double t_kill, t_restart;
    int64_t epoch_ns;                  /* real-time mode: CLOCK_MONOTONIC of tick 0 */
    uint32_t batch_id;                 /* real-time mode: the batch's number (fs_sim's), for the loops' sample files */
    int32_t rt_cpu;                    /* real-time mode: the CPU of fs_sim, the loops and the AIs' main threads; -1:
                                          step mode, nothing placed */
    _Atomic int32_t ended;             /* real-time mode: the last run whose ticks are over */
    _Atomic int32_t v_end[FS_NV];      /* real-time mode: the tick at which vehicle v's run ended (its world ended
                                          after it, or the scenario ran out), -1 while it goes on */
    int32_t nboxes;                    /* the street's boxes (scene_boxes), for foresight's AI */
    double boxes[FS_MAX_BOXES][4];
};

/* the frame's record: vehicle k's fast signals of tick `tick` of run `run` */
struct fs_frame_rec {
    int32_t run, tick;
    double t;
    struct fs_fast fast;
};

struct fs_frame_obj {
    uint32_t magic, version;
    _Atomic uint64_t seq;
    _Atomic uint64_t w[FS_WORDS(struct fs_frame_rec)];   /* struct fs_frame_rec, as words */
};

/* an observation entry's record */
struct fs_obs_rec {
    int32_t run, tick;
    struct fs_meas m;
};

struct fs_obs_entry {
    _Atomic uint64_t seq;
    _Atomic uint64_t w[FS_WORDS(struct fs_obs_rec)];     /* struct fs_obs_rec, as words */
};

struct fs_obs_obj {
    uint32_t magic, version;
    struct fs_obs_entry e[FS_OBS_RING];   /* tick k in e[k % FS_OBS_RING] */
};

/* One tick's held command, after the loop's tick (fs_hold.cmd): foresight's AI reads that of the tick before its
   cycle (real-time mode: from the ring, so that a late AI still reads the right one) */
struct fs_hold_rec {
    int32_t run, tick;
    double cmd[2];
};

struct fs_hold_ent {
    _Atomic uint64_t seq;
    _Atomic uint64_t w[FS_WORDS(struct fs_hold_rec)];    /* struct fs_hold_rec, as words */
};

/* A late publication (M4): adopted by the loop after its release tick. What the loop did from the release tick
   to the tick before the adoption: its ticks by mode (foresight: reflex_tick.h FS_MODE_*; the other loops:
   0 the held AI command, 2 a brake rule braking, 5 the controlled stop after the watchdog), of those ticks how
   many with the AI late (foresight: 150 ms without a command; the others: the watchdog's 250 ms), with a valid
   reflex in use (foresight), and the ticks the loop did not run (no frame seen). */
enum { FS_LATE_COMMAND = 0, FS_LATE_REFLEX = 1 };
struct fs_late {
    int32_t kind;                      /* FS_LATE_COMMAND or FS_LATE_REFLEX */
    int32_t release_tick, adopt_tick;
    uint16_t modes[6];
    uint16_t ai_late, rx_valid, not_run, pad;
};

/* M4 (decision 23): the loop's record of each tick of a run, one byte per tick: whether it ran, its mode, the AI
   late, a valid reflex in use, a reflex adopted (and in its release tick). fs_sim describes from it each reflex
   the build's AI makes that was not adopted, late or never (never published, never seen, rejected). */
#define FS_TI_MODE 0x07
#define FS_TI_AI_LATE 0x08
#define FS_TI_RX_VALID 0x10
#define FS_TI_RX_ATREL 0x20
#define FS_TI_RX_ADOPT 0x40
#define FS_TI_RAN 0x80

/* what the loop did from tick r to tick a - 1, from its per-tick record */
static inline void fs_late_fill(const unsigned char *ti, int r, int a, struct fs_late *L)
{
    for (int j = r < 0 ? 0 : r; j < a && j < FS_MAX_TICKS; j++) {
        unsigned c = ti[j];
        if (!(c & FS_TI_RAN)) {
            L->not_run++;
            continue;
        }
        L->modes[c & FS_TI_MODE]++;
        if (c & FS_TI_AI_LATE) L->ai_late++;
        if (c & FS_TI_RX_VALID) L->rx_valid++;
    }
}

/* The loop's record of its present tick, behind the object's sequence word */
struct fs_cmd_rec {
    int32_t run, tick;
    double u[2];                       /* the command of the tick */
    struct fs_cmd_pub held;            /* the held AI command and its observation */
    int32_t has_held;
    double last_out_t;
    int32_t braking;                   /* a brake rule brakes in this tick */
    int32_t has_trig;
    double first_trig;                 /* a brake rule's first trigger in this run */
    double hold_cmd[2];                /* the held command (fs_hold.cmd) after this tick: foresight's AI reads
                                          it at its cycle as the reference's self.cmd */
    /* foresight's loop: the reflex handover (PLAN.md 3) and the loop's modes in this run */
    int32_t mode;                      /* this tick's mode (reflex_tick.h FS_MODE_*) */
    uint32_t modes[6];                 /* ticks by mode */
    uint32_t rx_adopted, rx_at_release, rx_rejected;
    int32_t rx_last_reject;            /* the reason of the last rejection (handover.h), -1 if none */
    double rx_t_obs;                   /* the observation time of the reflex in use, -1 if none */
    int32_t rx_model;                  /* the reflex in use has a fit (1) or not (0), -1 if none (fs_rec: truth.h) */
};

struct fs_cmd_obj {
    uint32_t magic, version;
    _Atomic uint64_t seq;
    _Atomic uint64_t rec[FS_WORDS(struct fs_cmd_rec)];   /* struct fs_cmd_rec, as words */
    uint32_t adopted;                  /* publications adopted in this run */
    /* every publication adopted in this run (any mode): */
    uint32_t cmd_at_release;           /* commands adopted in their release tick */
    uint32_t cmd_skipped, rx_skipped;  /* publications never seen: the next was there before the loop looked */
    uint32_t dead_adopted;             /* kill runs: adopted with a release tick at or after the kill's tick, from
                                          an observation before the restart time (computed before the AI's death) */
    /* real-time mode (M4): */
    uint32_t rt_ticks;                 /* ticks the loop ran in this run */
    uint32_t rt_skipped;               /* ticks it did not run: the frame was gone when it looked */
    uint32_t rt_pulses, rt_nonew;      /* its timer's pulses in the run, and those that found no new frame (not printed) */
    uint32_t rt_early;                 /* ticks k done at the loop's n-th pulse of the run with n <= k, an earlier pulse
                                          than tick k's own, the (k + 1)-th: the loop found fs_sim's frame k already
                                          written then. It counts pulses, not time, and can happen only after a skip
                                          (one tick per pulse at most); information, not part of "clean" */
    uint32_t rt_cpus;                  /* the CPUs the loop ran its ticks on in this run (bit c: CPU c, 31 and above in
                                          bit 31), each read after the command is written */
    int32_t rt_pin;                    /* the CPU the loop runs on (its run mask), -1 if none was set */
    int64_t rt_arm_first_ns, rt_arm_period_ns; /* its timer as it armed it for this run: the first pulse from T0 and
                                          the period, ns (PLAN.md 2.3: 1 ms and 1 ms); FS_ARM_NONE in step mode */
    unsigned char rt_tinfo[FS_MAX_TICKS]; /* the loop's record of each tick of the run (FS_TI_ bits) */
    uint32_t nlate_cmd, nlate_rx;      /* late publications described in late_cmd[] and late_rx[] */
    uint32_t late_more;                /* those beyond the room (never, by its size; S4 checks it is 0) */
    struct fs_late late_cmd[FS_LATE_MAX], late_rx[FS_LATE_MAX];
    _Atomic int32_t rt_final;          /* the run whose counts above are final (the loop has seen its end) */
    struct fs_hold_ent hold_ring[FS_HOLD_RING];   /* tick k in hold_ring[k % FS_HOLD_RING] */
};

/* One publication of an AI: its command and the tick it is released at, its number (the object's pubno when it
   was published) and when (CLOCK_MONOTONIC, real-time mode: M2). Foresight's AI also publishes its reflex, in the
   three slots of its object (handover.h, PLAN.md 3). */
struct fs_ai_pub {
    int32_t release_tick;
    struct fs_cmd_pub cmd;
    uint64_t pubno;
    int64_t pub_ns;
};

struct fs_ai_obj {
    uint32_t magic, version;
    _Atomic int32_t run;               /* the run the AI is in (step mode: ready when equal to the sim's) */
    _Atomic int32_t done_tick;         /* step mode: the last tick whose work is done */
    _Atomic uint64_t pubno;            /* publications so far in this run; the last one is in pub */
    _Atomic uint64_t pub_seq;          /* pub's sequence word: odd while the AI writes it, even when complete */
    _Atomic uint64_t pub[FS_WORDS(struct fs_ai_pub)];    /* struct fs_ai_pub, as words */
    uint32_t cycles;                   /* cycles computed in this run */
    int32_t pid;                       /* the AI's process */
    uint32_t incarnation;              /* 1 when the object is made; each restarted AI adds 1 */
    _Atomic int32_t back;              /* a restarted AI: the run it has rejoined (0: none) */
    uint32_t rx_published;             /* foresight: reflexes published (named in the header) in this run */
    int64_t rx_pub_ns;                 /* real-time mode: when the AI named reflex rx_pub_no (CLOCK_MONOTONIC, just
                                          before the header's store: M2) */
    uint64_t rx_pub_no;
    /* real-time mode (M4): cycles not run because the observation was gone (overwritten), and cycles whose
       schedule started from a held command that was not the one of the tick before (the loop skipped it) */
    uint32_t rt_missed_cycles, rt_stale;
    /* real-time mode, the slot's order (PLAN.md 2.3): cycles that found, at their first try in their slot, the
       observation of their tick not yet written (the AI before fs_sim), or foresight's held command of the tick
       before not yet written (the AI before the loop); each is tried again at the next slot. Information, not
       part of "clean" */
    uint32_t rt_wait_obs, rt_wait_hold;
    /* real-time mode: the least and the most of the times its timer was armed for in this run, each from the start
       of the tick it was armed for, ns (PLAN.md 2.3: 0); INT64_MAX and INT64_MIN (set at START) if it armed none */
    int64_t rt_slot_lo_ns, rt_slot_hi_ns;
    /* real-time mode, where the AI ran (PLAN.md 2.1): the CPUs of its main thread at its timer pulses (bit c: CPU c,
       31 and above in bit 31), the CPU it was placed on (-1: none), and foresight's: the CPUs its fit thread ran on,
       read before and after each fit, and whether the fit's threads were all made before the main thread was
       placed (1), as none of them is meant to be placed */
    uint32_t rt_cpus, rt_fit_cpus;
    int32_t rt_pin, rt_fit_free;
    /* real-time mode, a restarted AI (PLAN.md 4.3): 1 if it was ready (its timer armed) only after its first cycle's
       slot at or after the restart time; that cycle's tick */
    int32_t rt_restart_late, rt_restart_tick;
    uint64_t rx_first;                 /* foresight: the number its first reflex of the run gets (set at START) */
    struct fs_ho ho;                   /* foresight: the reflex's three slots and header (PLAN.md 3) */
};

/* The fault injector's object (fs_fault, PLAN.md 4.4): what it has carried out. In step mode fs_sim pulses
   FS_PULSE_KILL between two ticks and waits until done has grown by one: by then every AI of the mask has
   been sent SIGKILL, and fs_fault has seen kill(pid, 0) fail with ESRCH or the AI's object name another pid. */
struct fs_fault_obj {
    uint32_t magic, version;
    _Atomic uint32_t done;             /* requests carried out */
    int32_t pids[FS_NV];               /* the pids it last signalled (0: none) */
    uint32_t kills, stops;             /* SIGKILLs and SIGSTOPs sent since it started */
    /* real-time mode: kills carried out on its own timer, and of them those it began after the AIs' work of the
       kill's tick was due (their slot, T0 + the kill's tick): an AI may then have done that tick's work */
    uint32_t rt_kills, rt_late;
    /* real-time mode: the times armed for the run's kill (or stop) and for the stall's end (-S), each from the start
       of its tick, ns (PLAN.md 2.3: -100 us); FS_ARM_NONE if not armed in the run */
    int64_t rt_arm_kill_ns, rt_arm_end_ns;
    _Atomic int32_t rt_run;            /* the run of its last real-time kill or stop */
    int32_t rt_kind;                   /* what it did then: 1 killed (fs_slm is configured to start the AIs again), 2 stopped (-S) */
};

/* Creates the object name afresh (an existing one is unlinked first), of size bytes, zeroed, and maps it
   read-write; NULL on an error. */
void *fs_shm_create(const char *name, size_t size);

/* As fs_shm_create, as root: the object is then given the owner uid, the group gid and the mode, which are to say
   who else may open it (the truth object and fs_rec's, truth.h; S8 checks it). fs_sim goes on writing through the
   mapping it made as root after it gives up root, as fs_fault does with /fs-fault; the recording on the VM
   (tests/target/rec_scenes.sh) needs it and checks it. NULL on an error. */
void *fs_shm_create_owned(const char *name, size_t size, uid_t uid, gid_t gid, mode_t mode);

/* Maps an existing object read-only, waiting up to wait_ms for it to appear with the right size;
   NULL on an error. */
const void *fs_shm_open_ro(const char *name, size_t size, int wait_ms);

/* Maps an existing object read-write, without creating it (a restarted AI's own object, which its loop
   still maps): NULL on an error or a size that differs. */
void *fs_shm_open_rw(const char *name, size_t size);

/* "/fs-v<k>-<what>" */
void fs_shm_name(char *buf, size_t n, int k, const char *what);

#endif
