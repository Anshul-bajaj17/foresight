/*
 * Stage 0: whether the toolchain builds for QNX 8.0 and the two mechanisms the loop is built on work on the
 * target (PLAN.md 2.1, 2.2):
 *   1. a periodic 1 ms timer whose expiries arrive as pulses on the program's own channel;
 *   2. a POSIX shared memory object written through one mapping and read through a read-only one.
 * It checks that they work, nothing more; it measures nothing.
 *
 * The pulse round trip of Trimaran's tests/stage0/hello.c (bcfe765, MIT) is the starting point.
 *
 * Exit status: 0 on PASS, 1 on FAIL.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/siginfo.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#define TICK_PULSE_CODE (_PULSE_CODE_MINAVAIL + 1)
#define TICKS           1000
#define SHM_NAME        "/fs-stage0"
#define SHM_SIZE        4096

static int fail(const char *what)
{
    printf("STAGE0 FAIL: %s: %s\n", what, strerror(errno));
    return 1;
}

static int timer_pulses(void)
{
    struct sigevent ev;
    struct itimerspec its;
    struct _pulse pulse;
    struct timespec now;
    timer_t timer;
    uint64_t start_ns;
    int chid, coid, got = 0;

    chid = ChannelCreate(_NTO_CHF_PRIVATE);
    if (chid == -1) return fail("ChannelCreate");
    coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1) return fail("ConnectAttach");
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, TICK_PULSE_CODE, 0);
    if (timer_create(CLOCK_MONOTONIC, &ev, &timer) == -1) return fail("timer_create");

    /* First expiry 10 ms from now, at an absolute time, then every 1 ms. */
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) return fail("clock_gettime");
    start_ns = (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec + 10000000u;
    memset(&its, 0, sizeof its);
    its.it_value.tv_sec = (time_t)(start_ns / 1000000000u);
    its.it_value.tv_nsec = (long)(start_ns % 1000000000u);
    its.it_interval.tv_nsec = 1000000L;
    if (timer_settime(timer, TIMER_ABSTIME, &its, NULL) == -1) return fail("timer_settime");

    while (got < TICKS) {
        if (MsgReceivePulse(chid, &pulse, sizeof pulse, NULL) == -1) return fail("MsgReceivePulse");
        if (pulse.code != TICK_PULSE_CODE) {
            printf("STAGE0 FAIL: unexpected pulse code %d\n", (int)pulse.code);
            return 1;
        }
        got++;
    }
    (void)timer_delete(timer);
    (void)ConnectDetach(coid);
    (void)ChannelDestroy(chid);
    printf("periodic 1 ms timer: %d pulses received on the program's own channel\n", got);
    return 0;
}

static int shared_object(void)
{
    unsigned char *w, *r;
    int fdw, fdr, i;

    (void)shm_unlink(SHM_NAME);
    fdw = shm_open(SHM_NAME, O_RDWR | O_CREAT | O_EXCL, 0644);
    if (fdw == -1) return fail("shm_open for writing");
    if (ftruncate(fdw, SHM_SIZE) == -1) return fail("ftruncate");
    w = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fdw, 0);
    if (w == MAP_FAILED) return fail("mmap for writing");
    for (i = 0; i < SHM_SIZE; i++) w[i] = (unsigned char)(i * 7 + 3);

    fdr = shm_open(SHM_NAME, O_RDONLY, 0);
    if (fdr == -1) return fail("shm_open read-only");
    r = mmap(NULL, SHM_SIZE, PROT_READ, MAP_SHARED, fdr, 0);
    if (r == MAP_FAILED) return fail("mmap read-only");
    for (i = 0; i < SHM_SIZE; i++) {
        if (r[i] != (unsigned char)(i * 7 + 3)) {
            printf("STAGE0 FAIL: shared object byte %d reads %d\n", i, (int)r[i]);
            return 1;
        }
    }
    w[0] = 0xA5;
    if (r[0] != 0xA5) {
        printf("STAGE0 FAIL: a write through one mapping is not seen through the other\n");
        return 1;
    }
    (void)munmap(r, SHM_SIZE);
    (void)munmap(w, SHM_SIZE);
    (void)close(fdr);
    (void)close(fdw);
    if (shm_unlink(SHM_NAME) == -1) return fail("shm_unlink");
    printf("shared object: %d bytes written through one mapping, read through a read-only one\n", SHM_SIZE);
    return 0;
}

int main(void)
{
    struct utsname u;

    if (uname(&u) != 0) return fail("uname");
    printf("stage 0 on %s %s %s, %s, node %s, pid %d\n", u.sysname, u.release, u.version, u.machine,
           u.nodename, (int)getpid());
    if (timer_pulses() != 0) return 1;
    if (shared_object() != 0) return 1;
    printf("STAGE0 PASS\n");
    return 0;
}
