/*
 * probe_abilities: what a process of this project can do once it has given up root (PLAN.md 5.1, 5.3), to
 * confirm on the target the abilities privilege.h lists for each process. Run as root on the target, on the
 * image without the policy and on the image with it. It judges nothing: it tries each operation the process
 * will do and prints one line for each. Its transcript describes how the target behaved and stays private
 * (decision 14).
 *
 *   probe_abilities -w WHO [-k KEEP] [-u UID[:GID]] [-n NAME] [-c NAME] [-s SECONDS] [-p SECONDS] [-L]
 *
 *   WHO   sim, loop, ai, rec or fault: that process's user, group, type and abilities (privilege.h)
 *   -k    keep these abilities instead ("none" for none), e.g. -k pathspace,public_channel
 *   -u    run as this user (and group) instead, e.g. -u 985:985
 *   -n    the name to attach (default the process's own: fs-sim, fs-loop-0, fs-ai-0, fs-rec, fs-fault)
 *   -c    also open this name, which another probe has attached (-s), and send it one pulse
 *   -s    serve: give up root, attach the name, print the pulses that arrive for this many seconds, end
 *   -p    pause this many seconds at the end, for "pidin -p <pid> users" and "pidin -p <pid> abilities"
 *   -L    lock its memory (mlockall) while still root instead of after, to try whether fs_loop could do without
 *         MEM_LOCK
 *
 * Before it gives up root it starts two processes to be signalled: one of the AI's user (983) and one of
 * another user (982, or 981 when the probe itself is 982), which also makes the shared object
 * /fs-probe-<pid>-o, mode 0644. Each ends by itself once the probe has ended. It also makes, as root, the object
 * /fs-probe-<pid>-r and maps it read-write, as fs_fault makes /fs-fault. Then fs_drop_root(), and then:
 *
 *     probe: <operation>: ok
 *     probe: <operation>: refused: <error>
 *     probe: info: <what was seen>
 *
 * Exit status 0 if it ran, 1 if it could not give up root, 2 on wrong use.
 */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <secpol/secpol.h>

#include "ipc.h"
#include "privilege.h"
#include "shm.h"

#define OBJ_SIZE 4096
#define PROBE_MAGIC 0x46535052u        /* "FSPR" */
#define CODE_SELF 10                   /* the probe's own pulse codes, on top of _PULSE_CODE_MINAVAIL */
#define CODE_TIMER 11
#define CODE_OTHER 12

static void result(const char *op, int ok, int err)
{
    if (ok) printf("probe: %s: ok\n", op);
    else printf("probe: %s: refused: %s\n", op, strerror(err));
    fflush(stdout);
}

static sigjmp_buf segv_jmp;

static void on_segv(int sig)
{
    (void)sig;
    siglongjmp(segv_jmp, 1);
}

/* 1 if a word could be written at p; a fault there is caught */
static int try_write(void *p)
{
    struct sigaction sa, old_segv, old_bus;
    volatile uint32_t *volatile w = p;
    volatile int wrote = 0;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_segv;
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    if (sigsetjmp(segv_jmp, 1) == 0) {
        *w = PROBE_MAGIC;
        wrote = 1;
    }
    sigaction(SIGSEGV, &old_segv, NULL);
    sigaction(SIGBUS, &old_bus, NULL);
    return wrote;
}

static void sleep_ms(long ms)
{
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}

/* A process to be signalled, of the given user; with obj, it also makes that shared object (mode 0644) and
   writes PROBE_MAGIC into it. It ends once its parent has (or after 30 s). */
static pid_t start_victim(uid_t uid, gid_t gid, const char *obj)
{
    pid_t parent = getpid(), pid = fork();
    if (pid != 0) return pid;
    if (setgroups(1, &gid) == -1 || setgid(gid) == -1 || setuid(uid) == -1) _exit(3);
    if (obj != NULL) {
        uint32_t *p = fs_shm_create(obj, OBJ_SIZE);
        if (p != NULL) *(volatile uint32_t *)p = PROBE_MAGIC;
    }
    for (int i = 0; i < 300 && getppid() == parent; i++) sleep_ms(100);
    if (obj != NULL) shm_unlink(obj);
    _exit(0);
}

/* Receives on chid for up to ms milliseconds, answering each _IO_CONNECT message with EOK, until a pulse of code
   want (any of the probe's, if want < 0) arrives. 0 with its code and value, or -1 with errno. */
static int serve(int chid, long ms, int want, int *code, int *value)
{
    union {
        struct _pulse pulse;
        uint16_t type;
        char buf[256];
    } msg;
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        long left = ms - ((long)(t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000L);
        if (left <= 0) {
            errno = ETIMEDOUT;
            return -1;
        }
        uint64_t ns = (uint64_t)left * 1000000u;
        if (TimerTimeout(CLOCK_MONOTONIC, (int)_NTO_TIMEOUT_RECEIVE, NULL, &ns, NULL) == -1) return -1;
        rcvid_t rcvid = MsgReceive(chid, &msg, sizeof msg, NULL);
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
            int c = msg.pulse.code - _PULSE_CODE_MINAVAIL;
            if (want >= 0 && c != want) continue;
            *code = c;
            *value = msg.pulse.value.sival_int;
            return 0;
        }
        if (msg.type == _IO_CONNECT) MsgReply(rcvid, EOK, NULL, 0);
        else MsgError(rcvid, ENOSYS);
    }
}

/* the self test's server: answers each _IO_CONNECT message (serve()) and waits for the pulse */
struct self_arg {
    int chid, got, value;
};

static void *self_server(void *p)
{
    struct self_arg *a = p;
    int code;
    a->got = serve(a->chid, 2000, CODE_SELF, &code, &a->value) == 0;
    return NULL;
}

static void *nothing(void *p)
{
    return p;
}

static void try_prio(int policy, int prio)
{
    char op[96];
    struct sched_param sp = {.sched_priority = prio}, old;
    int oldpol, rc;
    pthread_getschedparam(pthread_self(), &oldpol, &old);
    rc = pthread_setschedparam(pthread_self(), policy, &sp);
    snprintf(op, sizeof op, "priority %d %s", prio, policy == SCHED_FIFO ? "FIFO" : "RR");
    result(op, rc == 0, rc);
    pthread_setschedparam(pthread_self(), oldpol, &old);
}

static void try_kill(pid_t pid, int sig, const char *who)
{
    char op[128];
    snprintf(op, sizeof op, "kill(%s, %s)", who,
             sig == 0 ? "0" : sig == SIGKILL ? "SIGKILL" : sig == SIGSTOP ? "SIGSTOP" : "SIGCONT");
    result(op, kill(pid, sig) == 0, errno);
}

static const char *kill0(pid_t pid)
{
    if (kill(pid, 0) == 0) return "0 (there)";
    return errno == ESRCH ? "ESRCH (gone)" : strerror(errno);
}

int main(int argc, char **argv)
{
    const struct fs_identity *id = NULL;
    const char *keep = NULL, *name = NULL, *other_name = NULL;
    int serve_s = 0, pause_s = 0, lock_first = 0, opt;
    long u = -1, g = -1;
    while ((opt = getopt(argc, argv, "w:k:u:n:c:s:p:L")) != -1) {
        switch (opt) {
        case 'w': id = fs_identity_by_name(optarg); break;
        case 'k': keep = optarg; break;
        case 'u': {
            char *end;
            u = strtol(optarg, &end, 10);
            g = *end == ':' ? strtol(end + 1, &end, 10) : u;
            break;
        }
        case 'n': name = optarg; break;
        case 'c': other_name = optarg; break;
        case 's': serve_s = atoi(optarg); break;
        case 'p': pause_s = atoi(optarg); break;
        case 'L': lock_first = 1; break;
        default: id = NULL; optind = argc + 1; break;
        }
    }
    if (id == NULL || optind > argc || (u != -1 && (u <= 0 || g <= 0))) {
        fprintf(stderr, "usage: probe_abilities -w sim|loop|ai|rec|fault [-k KEEP] [-u UID[:GID]] [-n NAME] "
                        "[-c NAME] [-s SECONDS] [-p SECONDS] [-L]\n");
        return 2;
    }
    if (geteuid() != 0) {
        fprintf(stderr, "probe_abilities: run it as root: it gives up root itself, as the process would\n");
        return 2;
    }
    uid_t uid = u != -1 ? (uid_t)u : id->uid;
    gid_t gid = g != -1 ? (gid_t)g : id->gid;
    if (keep == NULL) keep = id->keep;
    if (name == NULL)
        name = strcmp(id->who, "sim") == 0 ? "fs-sim" : strcmp(id->who, "loop") == 0 ? "fs-loop-0"
             : strcmp(id->who, "ai") == 0  ? "fs-ai-0" : strcmp(id->who, "fault") == 0 ? "fs-fault" : "fs-rec";
    char own_obj[64], own_obj2[64], other_obj[64], root_obj[64], op[160];
    snprintf(own_obj, sizeof own_obj, "/fs-probe-%d", (int)getpid());
    snprintf(own_obj2, sizeof own_obj2, "/fs-probe-%d-b", (int)getpid());
    snprintf(other_obj, sizeof other_obj, "/fs-probe-%d-o", (int)getpid());
    snprintf(root_obj, sizeof root_obj, "/fs-probe-%d-r", (int)getpid());

    /* the processes to be signalled, while still root */
    uid_t other_uid = uid == FS_UID_LOOP ? FS_UID_SIM : FS_UID_LOOP;
    pid_t v_ai = -1, v_other = -1;
    if (serve_s == 0) {
        v_ai = start_victim(FS_UID_AI, FS_UID_AI, NULL);
        v_other = start_victim(other_uid, other_uid, other_obj);
    }
    /* as fs_fault's object: made while root, written through this mapping after root is given up */
    void *rootmap = serve_s == 0 ? fs_shm_create(root_obj, OBJ_SIZE) : NULL;

    int lock_rc = 0, lock_err = 0;
    if (lock_first) {
        lock_rc = mlockall(MCL_CURRENT | MCL_FUTURE);
        lock_err = errno;
    }

    /* The policy file as the default handle, opened while still root, so that the name of this process's type
       can be printed (secpol_get_type_name with no handle); nothing else uses it. Its result is not checked. */
    (void)secpol_open(NULL, SECPOL_USE_AS_DEFAULT);

    char why[256];
    unsigned flags = access("/proc/boot/secpol.bin", F_OK) == 0 ? 0u : FS_DROP_POLICY_OPTIONAL;
    if (fs_drop_root(id->type, uid, gid, keep, flags, why, sizeof why) != 0) {
        printf("probe: give up root as %s (%d:%d, %s, keep %s): refused: %s\n", id->program, (int)uid, (int)gid,
               id->type, keep, why);
        return 1;
    }
    {
        gid_t groups[8];
        int n = getgroups(8, groups);
        uint32_t policy = 0;
        int in_force = secpol_get_policy_id(&policy) == 0 && policy != SECPOL_POLICY_ID_NO_POLICY;
        const char *type = fs_policy_typed() ? secpol_get_type_name(NULL, secpol_type_id()) : NULL;
        printf("probe: as %s: pid=%d uid=%d euid=%d gid=%d egid=%d groups=%d%s%d policy=%s type=%s keep=%s\n",
               id->program, (int)getpid(), (int)getuid(), (int)geteuid(), (int)getgid(), (int)getegid(), n,
               n > 0 ? ":" : "", n > 0 ? (int)groups[0] : 0, in_force ? "yes" : "no", type ? type : "none", keep);
        fflush(stdout);
    }

    if (serve_s > 0) {
        struct fs_server srv;
        snprintf(op, sizeof op, "name_attach(\"%s\")", name);
        if (fs_server_attach(&srv, name) == -1) {
            result(op, 0, errno);
            return 0;
        }
        result(op, 1, 0);
        printf("probe: info: serving %s for %d s\n", name, serve_s);
        fflush(stdout);
        struct timespec t0, t;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (;;) {
            clock_gettime(CLOCK_MONOTONIC, &t);
            long left = (long)serve_s * 1000 - ((long)(t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000L);
            int code, value;
            if (left <= 0 || serve(srv.chid, left, -1, &code, &value) != 0) break;
            printf("probe: info: a pulse arrived on %s: code %d value %d\n", name, code, value);
            fflush(stdout);
        }
        return 0;
    }

    /* POSIX shared memory (PLAN.md 2.2) */
    snprintf(op, sizeof op, "make %s (mode 0644) and map it read-write", own_obj);
    void *mine = fs_shm_create(own_obj, OBJ_SIZE);
    result(op, mine != NULL, errno);
    if (mine != NULL) {
        int fd = shm_open(own_obj, O_RDONLY, 0);
        struct stat st;
        if (fd != -1 && fstat(fd, &st) == 0)
            printf("probe: info: %s has mode %03o, owner %d, group %d\n", own_obj, (unsigned)(st.st_mode & 0777),
                   (int)st.st_uid, (int)st.st_gid);
        if (fd != -1) close(fd);
    }
    const uint32_t *theirs = NULL;
    for (int i = 0; i < 20 && theirs == NULL; i++) {
        theirs = fs_shm_open_ro(other_obj, OBJ_SIZE, 100);
        if (theirs != NULL && *(const volatile uint32_t *)theirs != PROBE_MAGIC) {
            munmap((void *)(uintptr_t)theirs, OBJ_SIZE);
            theirs = NULL;
        }
    }
    snprintf(op, sizeof op, "map %s of user %d read-only", other_obj, (int)other_uid);
    result(op, theirs != NULL, errno);
    {
        int fd = shm_open(other_obj, O_RDWR, 0);
        snprintf(op, sizeof op, "open %s of user %d for writing (S8: must be refused)", other_obj, (int)other_uid);
        result(op, fd != -1, errno);
        if (fd != -1) close(fd);
    }

    if (rootmap != NULL) {
        int wrote = try_write(rootmap);
        snprintf(op, sizeof op, "write through the mapping of %s made while root (fs_fault's /fs-fault)", root_obj);
        result(op, wrote, EFAULT);
        int fd = shm_open(root_obj, O_RDWR, 0);
        snprintf(op, sizeof op, "open %s of root for writing (the AIs and fs_fault: must be refused)", root_obj);
        result(op, fd != -1, errno);
        if (fd != -1) close(fd);
    } else if (serve_s == 0) {
        printf("probe: info: %s could not be made as root: %s\n", root_obj, strerror(errno));
    }

    /* the channel and its name (ipc.h) */
    struct fs_server srv;
    int have_srv = fs_server_attach(&srv, name) == 0;
    snprintf(op, sizeof op, "a channel and its name \"%s\" (ChannelCreate(), name_attach())", name);
    result(op, have_srv, errno);
    if (have_srv) {
        struct self_arg sa = {srv.chid, 0, 0};
        pthread_t th;
        snprintf(op, sizeof op, "name_open(\"%s\"), its own, and a pulse to itself", name);
        if (pthread_create(&th, NULL, self_server, &sa) != 0) {
            printf("probe: %s: not tried (pthread_create failed)\n", op);
        } else {
            int coid = fs_name_open(name, 0);
            int sent = coid != -1 && fs_pulse(coid, 10, CODE_SELF, 42) == 0;
            int err = errno;
            pthread_join(th, NULL);
            result(op, sent && sa.got && sa.value == 42, sent ? ETIMEDOUT : err);
            if (coid != -1) ConnectDetach(coid);
        }
        int self = ConnectAttach(0, 0, srv.chid, _NTO_SIDE_CHANNEL, 0);
        result("ConnectAttach() to its own channel (for a timer's pulse)", self != -1, errno);
        if (self != -1) {
            struct sigevent ev;
            timer_t tid;
            SIGEV_PULSE_INIT(&ev, self, 10, _PULSE_CODE_MINAVAIL + CODE_TIMER, 0);
            int made = timer_create(CLOCK_MONOTONIC, &ev, &tid) == 0;
            result("timer_create() on CLOCK_MONOTONIC with SIGEV_PULSE", made, errno);
            if (made) {
                struct itimerspec its = {{0, 1000000L}, {0, 1000000L}};
                int got = 0, code, value;
                if (timer_settime(tid, 0, &its, NULL) == 0)
                    while (got < 20 && serve(srv.chid, 2000, CODE_TIMER, &code, &value) == 0) got++;
                timer_delete(tid);
                snprintf(op, sizeof op, "a periodic 1 ms timer's pulses (%d of 20 received)", got);
                result(op, got == 20, ETIMEDOUT);
            }
        }
    }
    struct timespec ts;
    result("clock_gettime(CLOCK_MONOTONIC)", clock_gettime(CLOCK_MONOTONIC, &ts) == 0, errno);

    /* priorities (PLAN.md 2.1): the project's, and 21, 63 and 64 for information */
    try_prio(SCHED_FIFO, 60);
    try_prio(SCHED_FIFO, 58);
    try_prio(SCHED_FIFO, 55);
    try_prio(SCHED_RR, 20);
    try_prio(SCHED_RR, 10);
    try_prio(SCHED_RR, 21);
    try_prio(SCHED_FIFO, 63);
    try_prio(SCHED_FIFO, 64);

    /* threads and memory (foresight's AI has worker threads; the loop locks its memory) */
    {
        pthread_t th;
        int rc = pthread_create(&th, NULL, nothing, NULL);
        if (rc == 0) pthread_join(th, NULL);
        result("pthread_create() and pthread_join()", rc == 0, rc);
        size_t n = (size_t)8 << 20;
        char *big = malloc(n);
        if (big != NULL) memset(big, 1, n);
        result("malloc() of 8 MB, touched", big != NULL, errno);
        free(big);
    }
    if (lock_first) {
        lock_rc = lock_rc == 0 ? 0 : -1;
        result("mlockall(MCL_CURRENT | MCL_FUTURE) while still root (-L)", lock_rc == 0, lock_err);
    } else {
        lock_rc = mlockall(MCL_CURRENT | MCL_FUTURE);
        lock_err = errno;
        result("mlockall(MCL_CURRENT | MCL_FUTURE)", lock_rc == 0, lock_err);
    }
    if (lock_rc == 0) {
        snprintf(op, sizeof op, "after mlockall: make and map %s", own_obj2);
        void *b = fs_shm_create(own_obj2, OBJ_SIZE);
        result(op, b != NULL, errno);
        const void *c = fs_shm_open_ro(other_obj, OBJ_SIZE, 0);
        snprintf(op, sizeof op, "after mlockall: map %s read-only", other_obj);
        result(op, c != NULL, errno);
        pthread_t th;
        int rc = pthread_create(&th, NULL, nothing, NULL);
        if (rc == 0) pthread_join(th, NULL);
        result("after mlockall: pthread_create()", rc == 0, rc);
        munlockall();
    }

    /* another process's channel (PLAN.md 5.2's table), when asked for */
    if (other_name != NULL) {
        int coid = fs_name_open(other_name, 2000);
        snprintf(op, sizeof op, "name_open(\"%s\"), another process's", other_name);
        result(op, coid != -1, errno);
        if (coid != -1) {
            snprintf(op, sizeof op, "a pulse to \"%s\"", other_name);
            result(op, fs_pulse(coid, 10, CODE_OTHER, (int)getpid()) == 0, errno);
        }
    }

    /* signals (fs_fault): a process of the AI's user, and one of another user */
    if (v_ai > 0) {
        try_kill(v_ai, 0, "a process of user 983");
        try_kill(v_ai, SIGSTOP, "a process of user 983");
        try_kill(v_ai, SIGCONT, "a process of user 983");
        if (kill(v_ai, SIGKILL) == 0) {
            result("kill(a process of user 983, SIGKILL)", 1, 0);
            const char *seen = kill0(v_ai);
            for (int i = 0; i < 200 && strncmp(seen, "ESRCH", 5) != 0; i++) {
                sleep_ms(1);
                seen = kill0(v_ai);
            }
            printf("probe: info: kill(pid, 0) on it after SIGKILL, before its parent has collected it: %s\n", seen);
            waitpid(v_ai, NULL, 0);
            printf("probe: info: kill(pid, 0) on it once collected: %s\n", kill0(v_ai));
            v_ai = -1;
        } else {
            result("kill(a process of user 983, SIGKILL)", 0, errno);
        }
    }
    if (v_other > 0) {
        snprintf(op, sizeof op, "a process of user %d", (int)other_uid);
        try_kill(v_other, 0, op);
        snprintf(op, sizeof op, "kill(a process of user %d, SIGKILL)",
                 (int)other_uid);
        if (kill(v_other, SIGKILL) == 0) {
            result(op, 1, 0);
            waitpid(v_other, NULL, 0);
            v_other = -1;
        } else {
            result(op, 0, errno);
        }
    }
    snprintf(op, sizeof op, "unlink %s of user %d (information)", other_obj, (int)other_uid);
    result(op, shm_unlink(other_obj) == 0, errno);

    shm_unlink(own_obj);
    shm_unlink(own_obj2);
    if (pause_s > 0) {
        printf("probe: info: pid %d pausing %d s\n", (int)getpid(), pause_s);
        fflush(stdout);
        sleep_ms((long)pause_s * 1000);
    }
    printf("probe: done\n");
    return 0;
}
