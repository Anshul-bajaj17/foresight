/*
 * Channels and pulses between the processes (QNX only; PLAN.md 2.4). Each of fs_sim, the loops and the
 * AIs has one channel, found by its name (name_attach / name_open, as Trimaran's services): "fs-sim",
 * "fs-loop-<k>", "fs-ai-<k>". Our code asks for each channel with a fixed priority (ipc.c), as each thread is
 * meant to keep its own priority (PLAN.md 2.1) when it receives a pulse. Only these pulses cross (PLAN.md
 * 2.4): fs_sim to the loops and the AIs, and each loop to fs_sim. An AI connects to no channel.
 */
#ifndef FS_IPC_H
#define FS_IPC_H

#include <stdint.h>
#include <sys/dispatch.h>
#include <time.h>

struct fs_server {
    name_attach_t *att;
    int chid;
};

/* Attaches a channel of fixed priority under name. 0, or -1 with errno. */
int fs_server_attach(struct fs_server *s, const char *name);

/* Waits for the next of this project's pulses (code from shm.h, value), answering each _IO_CONNECT message with EOK
   and dropping each pulse whose code is below _PULSE_CODE_MINAVAIL on the way. 0, or -1 with errno. */
int fs_server_pulse(struct fs_server *s, int *code, int *value);

/* name_open, trying again for up to wait_ms while the name does not exist yet. The connection, or -1. */
int fs_name_open(const char *name, int wait_ms);

/* MsgSendPulse of code (shm.h) and value at priority prio, which must be at most FS_PRIO_UNPRIV_MAX (shm.h: every
   pulse between our processes is in that range; PLAN.md 5.1): above it, -1 with EINVAL and nothing is sent.
   0, or -1 with errno. */
int fs_pulse(int coid, int prio, int code, int value);

/* Real-time mode (PLAN.md 2.1, 2.3): a process's own timer on CLOCK_MONOTONIC, whose pulse (code FS_PULSE_TIMER,
   the value given) goes to the process's own channel, as Trimaran's src/proxy/deadline.c arms its deadline. A
   timer is made for each run, with the run's number as its pulse's value, so that a pulse of an earlier run's
   timer still waiting in the channel is told apart and passed over. */
struct fs_rt_timer {
    int self;                          /* a connection to the process's own channel; -1 before the first timer */
    int has;
    timer_t tid;
};

/* A new timer for the run value (the one made before, if any, is deleted), pulsing at priority prio, disarmed.
   0, or -1 with errno. */
int fs_rt_timer_new(struct fs_rt_timer *t, const struct fs_server *s, short prio, int value);

/* Arms the timer to expire at the absolute CLOCK_MONOTONIC time when_ns, then every period_ns (0: once);
   when_ns 0 disarms it. 0, or -1 with errno. */
int fs_rt_timer_arm(struct fs_rt_timer *t, int64_t when_ns, int64_t period_ns);

/* CLOCK_MONOTONIC now, in ns */
int64_t fs_now_ns(void);

/* Asks for the calling thread to run on CPU cpu only (its run mask; PLAN.md 2.1's placement in real-time mode). 0, or -1 with
   errno. */
int fs_run_on_cpu(int cpu);

/* The CPU the calling thread is on now (SchedGetCpuNum()), as a bit for the records of where our threads ran (shm.h
   rt_cpus): bit c for CPU c, CPUs 31 and above in bit 31 */
uint32_t fs_cpu_bit(void);

/* M4 (decision 35): the resolution of CLOCK_MONOTONIC before measuring: clock_getres()'s, and the smallest step seen
   between two reads of the clock in n reads (ns; 0 if none seen). 0 if both are FS_CLOCK_RES_MAX_NS or finer, 1 if
   either is coarser or no step was seen ("failed"), -1 if clock_getres() failed. Its result goes only into the
   samples files. */
int fs_clock_check(int64_t *res_ns, int64_t *step_ns, int n);

#endif
