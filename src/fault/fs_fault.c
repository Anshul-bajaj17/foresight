/*
 * fs_fault: the fault injector (PLAN.md 2.1, 4.4). It kills the AIs (SIGKILL), or stops them and lets them go
 * on (SIGSTOP, SIGCONT: the stall test), and says in its own shared object /fs-fault what it has carried out
 * (shm.h, struct fs_fault_obj). It finds each AI's process in the AI's object (/fs-v<k>-ai, pid).
 *
 * Step mode (PLAN.md 2.4): fs_sim pulses fs_fault's channel "fs-fault" between two ticks, the value a mask of
 * vehicles (bit v). FS_PULSE_KILL sends SIGKILL to the AI of each vehicle of the mask, all of them first, and
 * then waits until each is gone: kill(pid, 0) fails with ESRCH, or the
 * AI's object names another pid (a restarted AI's).
 * FS_PULSE_STOP and FS_PULSE_CONT send SIGSTOP and SIGCONT. After each request it adds one to done, with
 * release ordering, after the pids it signalled and its counts; fs_sim waits for that. FS_PULSE_EXIT ends it.
 *
 * Real-time mode (PLAN.md 2.3, 4.4; fs_sim -R -K): fs_sim pulses FS_PULSE_START, the value the run's number, once
 * it has written /fs-run. For a run with a kill, fs_fault arms its own timer on CLOCK_MONOTONIC, a pulse to its own
 * channel, for T0 + the kill's tick k - 100 us, the kill's tick being the first tick at or after the kill time
 * (fs_sched.h). The build's semantics (decision 19): from the kill's tick on the AI does nothing (it publishes
 * nothing released at k and starts no cycle), and what it released before is kept. Slot j is T0 + j ms (PLAN.md
 * 2.3), the AIs' work of tick k is armed for slot k (meant to come after the loop's tick k - 1 and fs_sim's tick
 * k), and their work of tick k - 1 for slot k - 1: the kill is armed 900 us after the AIs' slot of tick k - 1 and
 * 100 us before their slot of tick k. It is no longer armed after fs_sim's frame of tick k, nor after the loop's
 * command k - 1 (both in slot k): neither depends on it, since the loop's command k - 1 uses only what was released
 * at k - 1 or before. The times it armed are recorded (rt_arm_kill_ns, rt_arm_end_ns). It then kills the AIs of the
 * run's active vehicles as in step mode (request(); done grows by one when they are gone) and counts the kill in
 * rt_kills, and in rt_late if it began after the AIs' slot of the kill's tick (an AI may then have done that tick's
 * work: fs_sim's counts show whether anything of it was adopted). With -S it stops them then instead, and lets them
 * go on at T0 + the restart's tick - 100 us. The kill is made even if the run's ticks are over by then (every world
 * has ended): fs_sim waits for it before the next run. In step mode START is not sent to it, and if it were, a run
 * in step mode arms nothing.
 *
 * Whom it signals: it runs as the AI's user (983), in a group of its own (985), and holds no SIGNAL ability
 * (privilege.h): it signals the AIs as their own user, and is meant to signal nobody else.
 * Its object is made while it is still root (owner root, mode 0644) and written through that mapping only, so
 * that the AIs, which are its user too, cannot write it; fs_sim maps it read-only.
 *
 * It fails closed: an AI that is not there to be signalled, a signal that is refused, or an AI that is still
 * there long after SIGKILL ends it with a message, and done is not increased.
 *
 *   fs_fault [-S]
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#include "fs_sched.h"
#include "ipc.h"
#include "privilege.h"
#include "shm.h"

/* fs_fault's own timer pulse (real-time mode), on its own channel: above the codes of shm.h */
#define FAULT_PULSE_TIMER 64
/* how long an AI may still be there after SIGKILL before that is an error: a guard, not a measurement */
#define FAULT_GONE_MS 5000

static struct fs_fault_obj *me;
static const struct fs_ai_obj *ai[FS_NV];  /* the AIs' objects, mapped again at each request */

static int die(const char *what)
{
    fprintf(stderr, "fs_fault: %s: %s\n", what, strerror(errno));
    return 1;
}

/* the AI's pid as its object says now: written by the AI (and by a restarted one) while fs_fault reads it */
static int32_t ai_pid(const struct fs_ai_obj *a)
{
    return *(const volatile int32_t *)&a->pid;
}

/* Maps vehicle v's AI object afresh (a new batch's AI makes a new one; a restarted AI keeps its own). */
static const struct fs_ai_obj *map_ai(int v)
{
    char name[64];
    if (ai[v] != NULL) munmap((void *)(uintptr_t)ai[v], sizeof *ai[v]);
    fs_shm_name(name, sizeof name, v, "ai");
    ai[v] = fs_shm_open_ro(name, sizeof *ai[v], 2000);
    if (ai[v] == NULL) {
        fprintf(stderr, "fs_fault: %s: %s\n", name, strerror(errno));
        return NULL;
    }
    if (ai[v]->magic != FS_AI_MAGIC || ai[v]->version != FS_OBJ_VERSION) {
        fprintf(stderr, "fs_fault: %s has the wrong magic number or version\n", name);
        return NULL;
    }
    return ai[v];
}

/* After SIGKILL: until the process is gone or the object names a restarted AI. 0, or -1 after FAULT_GONE_MS. */
static int wait_gone(int v, int32_t pid)
{
    struct timespec one_ms = {0, 1000000L};
    for (int i = 0; i < FAULT_GONE_MS; i++) {
        if (kill(pid, 0) == -1 && errno == ESRCH) return 0;
        if (ai_pid(ai[v]) != pid) return 0;
        nanosleep(&one_ms, NULL);
    }
    fprintf(stderr, "fs_fault: the AI of vehicle %d (pid %d) is still there %d ms after SIGKILL\n", v, (int)pid,
            FAULT_GONE_MS);
    return -1;
}

static const char *signame(int sig)
{
    return sig == SIGKILL ? "SIGKILL" : sig == SIGSTOP ? "SIGSTOP" : "SIGCONT";
}

/* One request: the signal to the AI of each vehicle of the mask, then (SIGKILL) until each is gone, then
   done + 1. 0, or -1 (the caller ends). */
static int request(int sig, unsigned mask)
{
    int32_t pid[FS_NV] = {0};
    if (mask == 0 || mask >= (1u << FS_NV)) {
        fprintf(stderr, "fs_fault: a request for no vehicle or for one that does not exist (mask %#x)\n", mask);
        return -1;
    }
    for (int v = 0; v < FS_NV; v++) {
        if (!(mask & (1u << v))) continue;
        if (map_ai(v) == NULL) return -1;
        pid[v] = ai_pid(ai[v]);
        if (pid[v] <= 0) {
            fprintf(stderr, "fs_fault: the AI of vehicle %d has no process in its object\n", v);
            return -1;
        }
    }
    for (int v = 0; v < FS_NV; v++) {
        if (!(mask & (1u << v))) continue;
        if (kill(pid[v], sig) == -1) {
            fprintf(stderr, "fs_fault: %s to the AI of vehicle %d (pid %d): %s\n", signame(sig), v, (int)pid[v],
                    strerror(errno));
            return -1;
        }
        me->pids[v] = pid[v];
        if (sig == SIGKILL) me->kills++;
        if (sig == SIGSTOP) me->stops++;
    }
    if (sig == SIGKILL)
        for (int v = 0; v < FS_NV; v++)
            if ((mask & (1u << v)) && wait_gone(v, pid[v]) != 0) return -1;
    atomic_fetch_add_explicit(&me->done, 1u, memory_order_release);
    return 0;
}

/* T0 + tick k + off_ns: the absolute CLOCK_MONOTONIC time of a phase within tick k (PLAN.md 2.3) */
static int64_t tick_ns(int64_t epoch_ns, int k, int64_t off_ns)
{
    return epoch_ns + (int64_t)k * 1000000 + off_ns;
}

/* the timer to an absolute CLOCK_MONOTONIC time in ns, or disarmed (0) */
static int arm(timer_t tid, int64_t when_ns)
{
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    its.it_value.tv_sec = (time_t)(when_ns / 1000000000);
    its.it_value.tv_nsec = (long)(when_ns % 1000000000);
    return timer_settime(tid, (int)TIMER_ABSTIME, &its, NULL);
}

static int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

int main(int argc, char **argv)
{
    int stall = 0, opt;
    while ((opt = getopt(argc, argv, "S")) != -1) {
        if (opt != 'S') {
            fprintf(stderr, "usage: fs_fault [-S]   (-S: in real-time mode, stall the AIs instead of killing them)\n");
            return 2;
        }
        stall = 1;
    }
    /* the object first, while still root: its owner is root, so the AIs (fs_fault's user) cannot write it */
    me = fs_shm_create("/fs-fault", sizeof *me);
    if (!me) return die("/fs-fault");
    /* its priority: fs_slm is configured to start it at 58 FIFO (<SLM:priority>, tests/target/fs_slm.sh), above the range our image asks
       for a process without the PRIORITY ability (shm.h, FS_PRIO_UNPRIV_MAX; PLAN.md 5.1, decision 32); the
       policy allows that for its type as root only (image/fs.secpol). fs_fault never sets a priority itself:
       it checks that it was started at its priority, ends if not, and fs_not_root() then denies and locks PRIORITY
       (S9 checks that the running process holds none) */
    {
        struct sched_param sp;
        int policy;
        if (pthread_getschedparam(pthread_self(), &policy, &sp) != 0) return die("priority");
        if (policy != SCHED_FIFO || sp.sched_priority != FS_PRIO_FAULT) {
            fprintf(stderr, "fs_fault: started at priority %d (policy %d), not %d FIFO: fs_slm.sh's <SLM:priority> asks for it\n",
                    sp.sched_priority, policy, FS_PRIO_FAULT);
            return 1;
        }
    }
    if (fs_not_root(FS_WHO_FAULT) != 0) return 1;
    me->magic = FS_FAULT_MAGIC;
    me->version = FS_OBJ_VERSION;
    atomic_store_explicit(&me->done, 0u, memory_order_release);

    const struct fs_run_obj *run = fs_shm_open_ro("/fs-run", sizeof *run, 20000);
    if (!run) return die("/fs-run");
    if (run->magic != FS_RUN_MAGIC || run->version != FS_OBJ_VERSION) {
        fprintf(stderr, "fs_fault: /fs-run has the wrong magic number or version\n");
        return 1;
    }
    struct fs_server srv;
    if (fs_server_attach(&srv, "fs-fault") == -1) return die("fs-fault");
    /* real-time mode: a timer that pulses this process's own channel */
    int self = ConnectAttach(0, 0, srv.chid, _NTO_SIDE_CHANNEL, 0);
    if (self == -1) return die("ConnectAttach to its own channel");
    struct sigevent ev;
    timer_t tid;
    /* at FS_PRIO_PULSE, as fs_sim's pulses to it; its thread runs at its own 58, at which fs_slm is configured to start it (above) */
    SIGEV_PULSE_INIT(&ev, self, FS_PRIO_PULSE, _PULSE_CODE_MINAVAIL + FAULT_PULSE_TIMER, 0);
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) return die("timer_create");

    /* the armed real-time fault: at when_ns, for run armed_run; phase 0 the kill (or stop), 1 the stall's end;
       slot_ns: the AIs' slot of the kill's tick (T0 + k ms) */
    int armed = 0, phase = 0;
    int32_t armed_run = 0;
    unsigned rt_mask = 0;
    int64_t when_ns = 0, slot_ns = 0;
    for (;;) {
        int code, value;
        if (fs_server_pulse(&srv, &code, &value) == -1) return die("receive");
        switch (code) {
        case FS_PULSE_EXIT:
            return 0;
        case FS_PULSE_KILL:
        case FS_PULSE_STOP:
        case FS_PULSE_CONT:
            if (request(code == FS_PULSE_KILL ? SIGKILL : code == FS_PULSE_STOP ? SIGSTOP : SIGCONT, (unsigned)value) != 0)
                return 1;
            break;
        case FS_PULSE_START:
            armed = 0;
            me->rt_arm_kill_ns = me->rt_arm_end_ns = FS_ARM_NONE;
            if (arm(tid, 0) == -1) return die("timer_settime");
            if (run->mode != FS_MODE_REALTIME || !run->has_kill) break;
            armed_run = value;
            rt_mask = 0;
            for (int v = 0; v < FS_NV; v++)
                if (run->active[v]) rt_mask |= 1u << v;
            if (rt_mask == 0) break;
            phase = 0;
            when_ns = tick_ns(run->epoch_ns, fs_first_tick_at(run->t_kill), -100000);
            slot_ns = tick_ns(run->epoch_ns, fs_first_tick_at(run->t_kill), 0);
            me->rt_arm_kill_ns = when_ns - slot_ns;
            if (run->epoch_ns <= 0 || arm(tid, when_ns) == -1) return die("timer_settime");
            armed = 1;
            break;
        case FAULT_PULSE_TIMER:
            /* a pulse of a timer armed for an earlier run, or before its time, is passed over */
            if (!armed || now_ns() < when_ns) break;
            if (atomic_load_explicit(&run->run, memory_order_acquire) != armed_run) {
                armed = 0;
                break;
            }
            if (!stall) {
                armed = 0;
                me->rt_kills++;
                if (now_ns() > slot_ns) me->rt_late++;
                me->rt_kind = 1;
                atomic_store_explicit(&me->rt_run, armed_run, memory_order_relaxed);
                if (request(SIGKILL, rt_mask) != 0) return 1;
            } else if (phase == 0) {
                me->rt_kind = 2;
                atomic_store_explicit(&me->rt_run, armed_run, memory_order_relaxed);
                if (request(SIGSTOP, rt_mask) != 0) return 1;
                phase = 1;
                when_ns = tick_ns(run->epoch_ns, fs_first_tick_at(run->t_restart), -100000);
                me->rt_arm_end_ns = when_ns - tick_ns(run->epoch_ns, fs_first_tick_at(run->t_restart), 0);
                if (arm(tid, when_ns) == -1) return die("timer_settime");
            } else {
                armed = 0;
                if (request(SIGCONT, rt_mask) != 0) return 1;
            }
            break;
        default:
            break;
        }
    }
}
