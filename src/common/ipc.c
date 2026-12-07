/*
 * Channels and pulses (ipc.h). The server loop follows the documented name_attach() server pattern.
 */
#include "ipc.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>

#include "shm.h"

int fs_server_attach(struct fs_server *s, const char *name)
{
    int chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY | _NTO_CHF_DISCONNECT | _NTO_CHF_UNBLOCK);
    dispatch_t *dpp;
    if (chid == -1) return -1;
    dpp = dispatch_create_channel(chid, 0);
    if (dpp == NULL) return -1;
    s->att = name_attach(dpp, name, 0);
    if (s->att == NULL) return -1;
    s->chid = s->att->chid;
    return 0;
}

int fs_server_pulse(struct fs_server *s, int *code, int *value)
{
    union {
        struct _pulse pulse;
        uint16_t type;
        char buf[256];
    } msg;
    for (;;) {
        rcvid_t rcvid = MsgReceive(s->chid, &msg, sizeof msg, NULL);
        if (rcvid == -1) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(msg.pulse.scoid);
                continue;
            }
            if (msg.pulse.code < _PULSE_CODE_MINAVAIL) continue;
            *code = msg.pulse.code - _PULSE_CODE_MINAVAIL;
            *value = msg.pulse.value.sival_int;
            return 0;
        }
        if (msg.type == _IO_CONNECT) {
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        MsgError(rcvid, ENOSYS);
    }
}

int fs_name_open(const char *name, int wait_ms)
{
    struct timespec ten_ms = {0, 10000000L};
    for (int waited = 0;; waited += 10) {
        int coid = name_open(name, 0);
        if (coid != -1 || errno != ENOENT || waited >= wait_ms) return coid;
        nanosleep(&ten_ms, NULL);
    }
}

int fs_pulse(int coid, int prio, int code, int value)
{
    /* every pulse of ours is sent within the range our image asks for a process without the PRIORITY ability (shm.h,
       FS_PRIO_PULSE; PLAN.md 5.1, decision 32): one above it is a defect of the caller, refused before it is sent */
    if (prio > FS_PRIO_UNPRIV_MAX) {
        errno = EINVAL;
        return -1;
    }
    return MsgSendPulse(coid, prio, _PULSE_CODE_MINAVAIL + code, value);
}

int fs_rt_timer_new(struct fs_rt_timer *t, const struct fs_server *s, short prio, int value)
{
    struct sigevent ev;
    if (t->has) {
        timer_delete(t->tid);
        t->has = 0;
    }
    if (t->self == -1 && (t->self = ConnectAttach(0, 0, s->chid, _NTO_SIDE_CHANNEL, 0)) == -1) return -1;
    SIGEV_PULSE_INT_INIT(&ev, t->self, prio, (short)(_PULSE_CODE_MINAVAIL + FS_PULSE_TIMER), value);
    if (timer_create(CLOCK_MONOTONIC, &ev, &t->tid) == -1) return -1;
    t->has = 1;
    return 0;
}

int fs_rt_timer_arm(struct fs_rt_timer *t, int64_t when_ns, int64_t period_ns)
{
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    its.it_value.tv_sec = (time_t)(when_ns / 1000000000);
    its.it_value.tv_nsec = (long)(when_ns % 1000000000);
    its.it_interval.tv_sec = (time_t)(period_ns / 1000000000);
    its.it_interval.tv_nsec = (long)(period_ns % 1000000000);
    return timer_settime(t->tid, (int)TIMER_ABSTIME, &its, NULL);
}

int fs_run_on_cpu(int cpu)
{
    if (cpu < 0 || cpu > 31) {
        errno = EINVAL;
        return -1;
    }
    return ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << cpu)) == -1 ? -1 : 0;
}

uint32_t fs_cpu_bit(void)
{
    unsigned c = SchedGetCpuNum();
    return 1u << (c < 31u ? c : 31u);
}

int fs_clock_check(int64_t *res_ns, int64_t *step_ns, int n)
{
    struct timespec r;
    *res_ns = -1;
    *step_ns = 0;
    if (clock_getres(CLOCK_MONOTONIC, &r) == -1) return -1;
    *res_ns = (int64_t)r.tv_sec * 1000000000 + r.tv_nsec;
    int64_t prev = fs_now_ns();
    for (int i = 0; i < n; i++) {
        int64_t t = fs_now_ns();
        if (t != prev && (*step_ns == 0 || t - prev < *step_ns)) *step_ns = t - prev;
        prev = t;
    }
    /* failed: clock_getres() coarser than FS_CLOCK_RES_MAX_NS, or the smallest step seen coarser than that (every
       step is taken to be at least the clock's unit; it also holds the time between the two reads, so a slow read fails too),
       or no step seen at all */
    return *res_ns <= FS_CLOCK_RES_MAX_NS && *step_ns > 0 && *step_ns <= FS_CLOCK_RES_MAX_NS ? 0 : 1;
}

int64_t fs_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
