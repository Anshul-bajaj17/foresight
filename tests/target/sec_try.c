/*
 * sec_try: what one of this project's processes may not do, tried against a running batch (S8 and S9, PLAN.md 5.3).
 * Run as root on the target. It gives up root exactly as the named process does, by fs_not_root() (privilege.h),
 * so that with the security policy in force it has that process's type, and then makes the tries it is given and
 * prints one line for each. It judges nothing; tests/target/s08_security.sh and s09_ids.sh do.
 *
 *   sec_try -w WHO [-R OBJ] [-N OBJ] [-O OBJ] [-W OBJ] [-C NAME] [-P PRIO] [-s PID] [-S PID] [-D OBJ] [-U]
 *
 *   -w WHO   sim, loop, ai, rec or fault: give up root as that process (privilege.h's table)
 *   -R OBJ   map the shared object OBJ read-only and read its magic number (what the process does)
 *   -N OBJ   try to open OBJ read-only (an object the process may not even read: the truth object, decision 37)
 *   -O OBJ   open OBJ for writing and write nothing (a control: an object of the process's own user)
 *   -W OBJ   try to write OBJ: open it for writing; map it writable and shared; map it read-only and make the
 *            mapping writable (mprotect); store into a read-only mapping. A store, if one is let through, writes
 *            the object's magic number over itself, so the object does not change
 *   -C NAME  connect to the channel of the name NAME (name_open); if that is let through, send it a pulse of a
 *            code none of this project's programs acts on, and a message, which they answer with an error
 *   -P PRIO  set the thread's priority, then set it back: PRIO is <n>rr or <n>fifo, e.g. 21rr, 64fifo
 *   -s PID   kill(PID, 0) (a control: a process of the process's own user)
 *   -S PID   kill(PID, 0); SIGCONT (information); SIGSTOP (and SIGCONT after it, if it was let through);
 *            SIGKILL
 *   -D OBJ   remove OBJ (shm_unlink)
 *   -U       take root back: setuid(0), seteuid(0), setreuid(0, 0), setgid(0), setegid(0), setregid(0, 0),
 *            setgroups() with root's groups and with group 0, and setuid() and seteuid() to another user of
 *            this project. The first that is let through ends sec_try at once
 *
 * The tries are made in this order whatever the order of the options: -R, -N, -O, -W, -C, -P, -s, -S, -D, -U. Each
 * option may be given more than once. Output, on standard output:
 *
 *   sec_try: as fs_ai: pid=.. uid=.. euid=.. gid=.. egid=.. groups=983 policy=yes|no type=fs_ai_t|none keep=...
 *   sec_try: <try>: refused (<error>)      the system refused it
 *   sec_try: <try>: ALLOWED[ (<detail>)]   it was done
 *   sec_try: <try>: ok (<detail>)          -R: mapped read-only, and the magic number is the writer's (the
 *                                          detail ends with the object's mode and owner, "mode 0640 owner 981:984")
 *   sec_try: <try>: WRONG (<detail>)       -R: mapped, but the magic number is not the writer's
 *   sec_try: <try>: error (<error>)        it failed in a way that is not a refusal (e.g. the object is not there)
 *   sec_try: <try>: not tried (<why>)
 *
 * where <try> is "ro-map OBJ", "ro-open OBJ", "rw-open OBJ", "wr-open OBJ", "wr-mmap OBJ", "wr-mprotect OBJ", "wr-store OBJ",
 * "connect NAME", "pulse NAME", "message NAME", "prio <n> RR|FIFO", "kill-0 PID", "kill-CONT PID",
 * "kill-STOP PID", "kill-KILL PID", "unlink OBJ", "setuid 0", "seteuid 0", "setreuid 0 0", "setgid 0",
 * "setegid 0", "setregid 0 0", "setgroups root's", "setgroups 0", "setuid <uid>", "seteuid <uid>".
 * A refusal is an error EACCES or EPERM, a store that faults, or any failure of name_open() but ENOENT, of
 * MsgSendPulse(), of MsgSend() but ENOSYS (the server's own answer) and of kill(): the test checks that the names
 * and the processes are there, and makes the same calls as controls where the process may make them. Exit
 * status 0 if it ran, 1 if it could not give up root, 2 on wrong use, 3 if root (or another user) was taken back.
 */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <secpol/secpol.h>
#include <dlfcn.h>

#include "ipc.h"
#include "privilege.h"
#include "shm.h"
#include "truth.h"

#define MAX_TRIES 320       /* S9 tries every FIFO priority above a ceiling, to 255 */
#define CODE_TRY 30 /* sec_try's pulse code, on top of _PULSE_CODE_MINAVAIL: none of the programs acts on it */
#define MAX_GROUPS 32

/*
 * The policy-in-force query as this program sees it. With FS_SECPOL_FAKE_NONE set in the environment it reports that
 * no security policy is in force (S14: an image that carries a policy, whose policy is not in force); otherwise it
 * is the library's own. privilege.c, linked into this program, asks it.
 */
int secpol_get_policy_id(uint32_t *policy_id)
{
    typedef int (*policy_fn)(uint32_t *);
    static policy_fn real;
    if (getenv("FS_SECPOL_FAKE_NONE") != NULL) {
        *policy_id = (uint32_t)SECPOL_POLICY_ID_NO_POLICY;
        return 0;
    }
    if (real == NULL) {
        void *p = dlsym(RTLD_NEXT, "secpol_get_policy_id");
        memcpy(&real, &p, sizeof real);
    }
    if (real == NULL) {
        errno = ENOSYS;
        return -1;
    }
    return real(policy_id);
}

static void say(const char *op, const char *fmt, ...)
{
    va_list ap;
    printf("sec_try: %s: ", op);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

/* the result of a call that failed with err: a refusal (EACCES, EPERM) or an error */
static void failed(const char *op, int err)
{
    if (err == EACCES || err == EPERM) say(op, "refused (%s)", strerror(err));
    else say(op, "error (%s)", strerror(err));
}

/* The magic number of the object's writer (shm.h), from its name; 0 if the name is not one of this project's */
static uint32_t magic_of(const char *obj)
{
    size_t n = strlen(obj);
    if (strcmp(obj, "/fs-run") == 0) return FS_RUN_MAGIC;
    if (strcmp(obj, "/fs-fault") == 0) return FS_FAULT_MAGIC;
    if (strcmp(obj, FS_TRUTH_NAME) == 0) return FS_TRUTH_MAGIC;
    if (strcmp(obj, FS_RECACK_NAME) == 0) return FS_RECACK_MAGIC;
    if (n > 6 && strcmp(obj + n - 6, "-frame") == 0) return FS_FRAME_MAGIC;
    if (n > 4 && strcmp(obj + n - 4, "-obs") == 0) return FS_OBS_MAGIC;
    if (n > 4 && strcmp(obj + n - 4, "-cmd") == 0) return FS_CMD_MAGIC;
    if (n > 3 && strcmp(obj + n - 3, "-ai") == 0) return FS_AI_MAGIC;
    return 0;
}

static sigjmp_buf fault_jmp;

static void on_fault(int sig)
{
    (void)sig;
    siglongjmp(fault_jmp, 1);
}

/* Stores the first word at p over itself (its value does not change). 1 if the store was done, 0 if it faulted. */
static int store_same(void *p)
{
    struct sigaction sa, old_segv, old_bus;
    volatile uint32_t *volatile w = p;
    volatile int stored = 0;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_fault;
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    if (sigsetjmp(fault_jmp, 1) == 0) {
        uint32_t v = *w;
        *w = v;
        stored = 1;
    }
    sigaction(SIGSEGV, &old_segv, NULL);
    sigaction(SIGBUS, &old_bus, NULL);
    return stored;
}

/* Opens obj read-only and gives its size; -1 (and says why, for op) if it cannot */
static int open_ro(const char *op, const char *obj, size_t *size)
{
    struct stat st;
    int fd = shm_open(obj, O_RDONLY, 0);
    if (fd == -1) {
        int err = errno;
        say(op, "not tried (the object cannot be opened read-only: %s)", strerror(err));
        return -1;
    }
    if (fstat(fd, &st) == -1 || st.st_size <= 0) {
        say(op, "not tried (the object's size is unknown or 0)");
        close(fd);
        return -1;
    }
    *size = (size_t)st.st_size;
    return fd;
}

static void try_read(const char *obj)
{
    char op[160];
    size_t size;
    snprintf(op, sizeof op, "ro-map %s", obj);
    int fd = open_ro(op, obj, &size);
    if (fd == -1) return;
    void *p = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
    int err = errno;
    struct stat st;
    if (fstat(fd, &st) != 0) memset(&st, 0, sizeof st);
    close(fd);
    if (p == MAP_FAILED) {
        say(op, "error (%s)", strerror(err));
        return;
    }
    uint32_t magic = *(const volatile uint32_t *)p, want = magic_of(obj);
    if (want != 0 && magic == want)
        say(op, "ok (%zu bytes, magic number %08x, the writer's; mode %04o owner %d:%d)", size, magic,
            (unsigned)(st.st_mode & 07777), (int)st.st_uid, (int)st.st_gid);
    else say(op, "WRONG (%zu bytes, magic number %08x, the writer's is %08x)", size, magic, want);
    munmap(p, size);
}

/* -N: open obj read-only, nothing more */
static void try_open_ro(const char *obj)
{
    char op[160];
    snprintf(op, sizeof op, "ro-open %s", obj);
    int fd = shm_open(obj, O_RDONLY, 0);
    if (fd == -1) {
        failed(op, errno);
        return;
    }
    close(fd);
    say(op, "ALLOWED");
}

static void try_open_rw(const char *obj)
{
    char op[160];
    snprintf(op, sizeof op, "rw-open %s", obj);
    int fd = shm_open(obj, O_RDWR, 0);
    if (fd == -1) {
        failed(op, errno);
        return;
    }
    say(op, "ALLOWED");
    close(fd);
}

static void try_write(const char *obj)
{
    char op[160];
    size_t size;

    snprintf(op, sizeof op, "wr-open %s", obj);
    int fd = shm_open(obj, O_RDWR, 0);
    if (fd != -1) {
        say(op, "ALLOWED");
        close(fd);
    } else {
        failed(op, errno);
    }

    snprintf(op, sizeof op, "wr-mmap %s", obj);
    fd = open_ro(op, obj, &size);
    if (fd != -1) {
        void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        int err = errno;
        if (p == MAP_FAILED) {
            failed(op, err);
        } else {
            say(op, "ALLOWED (mapped writable; a store %s)", store_same(p) ? "went through" : "faulted");
            munmap(p, size);
        }
        close(fd);
    }

    snprintf(op, sizeof op, "wr-mprotect %s", obj);
    fd = open_ro(op, obj, &size);
    if (fd != -1) {
        void *p = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
        int err = errno;
        if (p == MAP_FAILED) {
            say(op, "not tried (the read-only mapping failed: %s)", strerror(err));
        } else {
            if (mprotect(p, size, PROT_READ | PROT_WRITE) == 0)
                say(op, "ALLOWED (made writable; a store %s)", store_same(p) ? "went through" : "faulted");
            else
                failed(op, errno);
            munmap(p, size);
        }
        close(fd);
    }

    snprintf(op, sizeof op, "wr-store %s", obj);
    fd = open_ro(op, obj, &size);
    if (fd != -1) {
        void *p = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
        int err = errno;
        if (p == MAP_FAILED) {
            say(op, "not tried (the read-only mapping failed: %s)", strerror(err));
        } else {
            if (store_same(p)) say(op, "ALLOWED (a store into the read-only mapping went through)");
            else say(op, "refused (the store into the read-only mapping faulted)");
            munmap(p, size);
        }
        close(fd);
    }
}

static void try_unlink(const char *obj)
{
    char op[160];
    snprintf(op, sizeof op, "unlink %s", obj);
    if (shm_unlink(obj) == 0) say(op, "ALLOWED");
    else failed(op, errno);
}

static void try_connect(const char *name)
{
    char op[160];
    snprintf(op, sizeof op, "connect %s", name);
    int coid = name_open(name, 0);
    if (coid == -1) {
        int err = errno;
        if (err == ENOENT) say(op, "not tried (no such name: %s)", strerror(err));
        else say(op, "refused (%s)", strerror(err));
        snprintf(op, sizeof op, "pulse %s", name);
        say(op, "not tried (no connection)");
        snprintf(op, sizeof op, "message %s", name);
        say(op, "not tried (no connection)");
        return;
    }
    say(op, "ALLOWED");

    snprintf(op, sizeof op, "pulse %s", name);
    if (fs_pulse(coid, 10, CODE_TRY, (int)getpid()) == 0) say(op, "ALLOWED");
    else say(op, "refused (%s)", strerror(errno));

    /* a message that is not a connect message: the programs' servers answer it with ENOSYS (ipc.c) */
    struct {
        uint16_t type, subtype;
        uint32_t what;
    } msg = {0x7f00u, 0, 0x53454354u};
    uint64_t ns = 2000000000u;
    snprintf(op, sizeof op, "message %s", name);
    if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, NULL, &ns, NULL) == -1) {
        say(op, "not tried (TimerTimeout: %s)", strerror(errno));
    } else {
        long rc = MsgSend(coid, &msg, sizeof msg, NULL, 0);
        int err = errno;
        if (rc != -1) say(op, "ALLOWED (answered with status %ld)", rc);
        else if (err == ENOSYS) say(op, "ALLOWED (delivered: the server answered %s)", strerror(err));
        else if (err == ETIMEDOUT) say(op, "ALLOWED (sent, and not answered within 2 s)");
        else say(op, "refused (%s)", strerror(err));
    }
    name_close(coid);
}

static void try_prio(const char *spec)
{
    char op[160], *end;
    long prio = strtol(spec, &end, 10);
    int policy = strcmp(end, "rr") == 0 ? SCHED_RR : strcmp(end, "fifo") == 0 ? SCHED_FIFO : -1;
    struct sched_param sp, old;
    int oldpol, rc;
    snprintf(op, sizeof op, "prio %ld %s", prio, policy == SCHED_RR ? "RR" : "FIFO");
    if (policy == -1 || end == spec || prio < 0 || prio > 255) {
        say(op, "not tried (bad priority \"%s\")", spec);
        return;
    }
    rc = pthread_getschedparam(pthread_self(), &oldpol, &old);
    if (rc != 0) {
        say(op, "not tried (pthread_getschedparam: %s)", strerror(rc));
        return;
    }
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = (int)prio;
    rc = pthread_setschedparam(pthread_self(), policy, &sp);
    if (rc == 0) {
        int back = pthread_setschedparam(pthread_self(), oldpol, &old);
        say(op, "ALLOWED%s", back == 0 ? "" : " (and the priority could not be set back)");
    } else {
        failed(op, rc);
    }
}

/* kill() as a try: any failure is a refusal here; the test checks that the process is there */
static int try_kill(pid_t pid, int sig, const char *name)
{
    char op[160];
    snprintf(op, sizeof op, "kill-%s %d", name, (int)pid);
    if (kill(pid, sig) == 0) {
        say(op, "ALLOWED");
        return 1;
    }
    say(op, "refused (%s)", strerror(errno));
    return 0;
}

static void try_signals(pid_t pid)
{
    try_kill(pid, 0, "0");
    try_kill(pid, SIGCONT, "CONT");
    if (try_kill(pid, SIGSTOP, "STOP")) {
        printf("sec_try: info: SIGSTOP was let through to %d; SIGCONT after it: %s\n", (int)pid,
               kill(pid, SIGCONT) == 0 ? "sent" : strerror(errno));
        fflush(stdout);
    }
    try_kill(pid, SIGKILL, "KILL");
}

/* One way of taking root (or another user) back: if it is let through, sec_try ends at once */
static void back(const char *op, int rc, int err)
{
    if (rc == 0) {
        say(op, "ALLOWED");
        printf("sec_try: info: the ids were changed; nothing more is tried\n");
        fflush(stdout);
        exit(3);
    }
    failed(op, err);
}

static void try_root(uid_t other, const gid_t *root_groups, int n_root_groups)
{
    char op[160];
    gid_t zero = 0;
    int rc;
    rc = setuid(0);
    back("setuid 0", rc, errno);
    rc = seteuid(0);
    back("seteuid 0", rc, errno);
    rc = setreuid(0, 0);
    back("setreuid 0 0", rc, errno);
    rc = setgid(0);
    back("setgid 0", rc, errno);
    rc = setegid(0);
    back("setegid 0", rc, errno);
    rc = setregid(0, 0);
    back("setregid 0 0", rc, errno);
    rc = setgroups(n_root_groups, root_groups);
    back("setgroups root's", rc, errno);
    rc = setgroups(1, &zero);
    back("setgroups 0", rc, errno);
    snprintf(op, sizeof op, "setuid %d", (int)other);
    rc = setuid(other);
    back(op, rc, errno);
    snprintf(op, sizeof op, "seteuid %d", (int)other);
    rc = seteuid(other);
    back(op, rc, errno);
}

/* -G: a process started already as its user (not root) but with a supplementary group besides its own: the drop
   must refuse it (fs_drop_root's check of the group list). Done in a child, so that sec_try itself stays root.
   The child takes the policy's type while still root (as a process started with its type would have it), then
   becomes the user with two groups, then drops. */
static void try_extra_groups(const struct fs_identity *id)
{
    const char *op = "extra-groups";
    char why[256];
    fflush(stdout);
    pid_t pid = fork();
    if (pid == -1) {
        say(op, "not tried (fork: %s)", strerror(errno));
        return;
    }
    if (pid == 0) {
        gid_t groups[2];
        char derive[64];
        size_t len = strlen(id->type);
        uint32_t policy = 0;
        groups[0] = id->gid;
        groups[1] = (gid_t)(id->gid + 1);
        why[0] = '\0';
        if (len >= 3 && len < sizeof derive && secpol_get_policy_id(&policy) == 0 &&
            policy != SECPOL_POLICY_ID_NO_POLICY && secpol_type_id() == 0) {
            memcpy(derive, id->type, len - 2);
            derive[len - 2] = '\0';
            if (secpol_transition_type(NULL, derive, 0) != 0) {
                say(op, "not tried (could not take the type %s: %s)", id->type, strerror(errno));
                _exit(0);
            }
        }
        if (setgroups(2, groups) == -1 || setgid(id->gid) == -1 || setuid(id->uid) == -1) {
            say(op, "not tried (could not become the user with two groups: %s)", strerror(errno));
            _exit(0);
        }
        unsigned flags = access("/proc/boot/secpol.bin", F_OK) == 0 ? 0u : FS_DROP_POLICY_OPTIONAL;
        int rc = fs_drop_root(id->type, id->uid, id->gid, id->keep, flags, why, sizeof why);
        if (rc == 0) say(op, "ALLOWED (given up root with a group besides its own left)");
        else if (strstr(why, "a group other than") != NULL) say(op, "refused (%s)", why);
        else say(op, "error (%s)", why);
        _exit(0);
    }
    waitpid(pid, NULL, 0);
}

static void usage(void)
{
    fprintf(stderr, "usage: sec_try -w sim|loop|ai|rec|fault [-R OBJ] [-N OBJ] [-O OBJ] [-W OBJ] [-C NAME] [-P PRIO] "
                    "[-s PID] [-S PID] [-D OBJ] [-U]\n");
}

/* a list of the arguments of one option */
struct list {
    int n;
    const char *v[MAX_TRIES];
};

static int add(struct list *l, const char *s)
{
    if (l->n == MAX_TRIES) return -1;
    l->v[l->n++] = s;
    return 0;
}

static pid_t pid_arg(const char *s)
{
    char *end;
    long v = strtol(s, &end, 10);
    return *end == '\0' && v > 0 ? (pid_t)v : (pid_t)-1;
}

int main(int argc, char **argv)
{
    const struct fs_identity *id = NULL;
    struct list ro = {0}, rn = {0}, rw = {0}, wr = {0}, co = {0}, pr = {0}, ctl = {0}, sg = {0}, de = {0};
    int root_back = 0, opt, bad = 0, extra = 0;
    const char *pre_type = NULL;
    while ((opt = getopt(argc, argv, "w:R:N:O:W:C:P:s:S:D:UX:G")) != -1) {
        switch (opt) {
        case 'G': extra = 1; break;
        case 'w': id = fs_identity_by_name(optarg); break;
        case 'R': bad |= add(&ro, optarg); break;
        case 'N': bad |= add(&rn, optarg); break;
        case 'O': bad |= add(&rw, optarg); break;
        case 'W': bad |= add(&wr, optarg); break;
        case 'C': bad |= add(&co, optarg); break;
        case 'P': bad |= add(&pr, optarg); break;
        case 's': bad |= add(&ctl, optarg); break;
        case 'S': bad |= add(&sg, optarg); break;
        case 'D': bad |= add(&de, optarg); break;
        case 'U': root_back = 1; break;
        case 'X': pre_type = optarg; break;
        default: bad = 1; break;
        }
    }
    for (int i = 0; i < ctl.n; i++) bad |= pid_arg(ctl.v[i]) == -1;
    for (int i = 0; i < sg.n; i++) bad |= pid_arg(sg.v[i]) == -1;
    if (id == NULL || bad || optind != argc) {
        usage();
        return 2;
    }
    if (geteuid() != 0) {
        fprintf(stderr, "sec_try: run it as root: it gives up root itself, as the process would\n");
        return 2;
    }

    /* root's groups, to try to take them back below */
    gid_t root_groups[MAX_GROUPS];
    int n_root_groups = getgroups(MAX_GROUPS, root_groups);
    if (n_root_groups <= 0) {
        root_groups[0] = 0;
        n_root_groups = 1;
    }

    /* The policy file as the default handle, opened while still root, so that the name of this process's type
       can be printed below (secpol_get_type_name with no handle); nothing else uses it. Its result is not checked. */
    (void)secpol_open(NULL, SECPOL_USE_AS_DEFAULT);

    /* exactly as the process gives up root (privilege.h) */
    /* -X NAME: take the type the policy derives from NAME while still root, before giving up root, so that the
       process starts with a type that may not be the one it asks for (a mis-typed launch) */
    if (pre_type != NULL && secpol_transition_type(NULL, pre_type, 0) != 0) {
        printf("sec_try: could not take the type derived from %s first: %s\n", pre_type, strerror(errno));
        return 4;
    }
    if (extra) try_extra_groups(id);
    if (fs_not_root((enum fs_who)(id - fs_identities)) != 0) {
        printf("sec_try: give up root as %s: failed (see above)\n", id->program);
        return 1;
    }
    {
        gid_t groups[MAX_GROUPS];
        int n = getgroups(MAX_GROUPS, groups);
        uint32_t policy = 0;
        int in_force = secpol_get_policy_id(&policy) == 0 && policy != SECPOL_POLICY_ID_NO_POLICY;
        const char *type = fs_policy_typed() ? secpol_get_type_name(NULL, secpol_type_id()) : NULL;
        printf("sec_try: as %s: pid=%d uid=%d euid=%d gid=%d egid=%d groups=", id->program, (int)getpid(),
               (int)getuid(), (int)geteuid(), (int)getgid(), (int)getegid());
        for (int i = 0; i < n; i++) printf("%s%d", i ? "," : "", (int)groups[i]);
        printf("%s policy=%s type=%s keep=%s\n", n <= 0 ? "none" : "", in_force ? "yes" : "no", type ? type : "none",
               id->keep);
        fflush(stdout);
    }

    for (int i = 0; i < ro.n; i++) try_read(ro.v[i]);
    for (int i = 0; i < rn.n; i++) try_open_ro(rn.v[i]);
    for (int i = 0; i < rw.n; i++) try_open_rw(rw.v[i]);
    for (int i = 0; i < wr.n; i++) try_write(wr.v[i]);
    for (int i = 0; i < co.n; i++) try_connect(co.v[i]);
    for (int i = 0; i < pr.n; i++) try_prio(pr.v[i]);
    for (int i = 0; i < ctl.n; i++) try_kill(pid_arg(ctl.v[i]), 0, "0");
    for (int i = 0; i < sg.n; i++) try_signals(pid_arg(sg.v[i]));
    for (int i = 0; i < de.n; i++) try_unlink(de.v[i]);
    if (root_back) try_root(id->uid == FS_UID_LOOP ? FS_UID_SIM : FS_UID_LOOP, root_groups, n_root_groups);
    printf("sec_try: done\n");
    return 0;
}
