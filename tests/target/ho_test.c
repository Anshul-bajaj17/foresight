/*
 * S5's program (PLAN.md 9.2): the reflex handover (handover.h) between two processes over POSIX shared
 * memory on the target, the writer in one process and the reader in another, as foresight's AI and loop.
 *
 *   ho_test stress N     a writer publishes N reflexes as fast as it can while a reader adopts what it can;
 *                        every adopted copy must be exactly the publication its number says (every byte),
 *                        the numbers must increase, the last publication must be adopted; as H11
 *                        (tests/host/test_handover.c), no copy may fail a check that only a torn copy past
 *                        the sequence check (checksum) or data the writer never writes (header, magic, size,
 *                        finiteness, time) could fail, and odd or torn copies must have been rejected at
 *                        least once: the concurrency was exercised. To make sure the reader is caught in the
 *                        middle of copies, a third process spins on the reader's processor (both pinned to
 *                        it, the writer to another, the processors chosen as H11 chooses them; the two at one
 *                        priority, round-robin, POSIX SCHED_RR), meant to let the reader be stopped in the
 *                        middle of its copies while the writer goes on (timing only; nothing in the code
 *                        under test)
 *   ho_test kill        a writer publishes 10, starts the 11th, writes half of it into the slot (the first
 *                        half of the slot's words, as fs_ho_end stores them) and is killed (SIGKILL, by itself
 *                        at that point); the header must still name the 10th, the half-written slot must stay
 *                        odd, the reader must adopt nothing new and reject nothing; a restarted
 *                        writer (from the shared object alone) then publishes the 11th, which is adopted
 *   ho_test delay        as kill, but the writer stops for 300 ms in the middle of the write and then
 *                        completes it: nothing is adopted during the stop, the 11th after it
 *
 * Prints "ok: ..." and "FAIL: ..." lines; exit status 0 when every check passed. Nothing is timed.
 */
#if defined(__linux__)
#define _GNU_SOURCE                    /* sched_setaffinity, for the host build's pinning (stress) */
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#if defined(__QNX__)
#include <sys/neutrino.h>              /* ThreadCtl: the stress run's pinning */
#include <sys/syspage.h>               /* the number of processors */
#endif

#include "handover.h"
#include "shm.h"

#define HO_NAME "/fs-ho-test"
#define CTL_NAME "/fs-ho-ctl"

struct ctl {
    _Atomic int phase;                 /* set by the parent: 0 running, 1 snapshot, 2 finish */
    _Atomic int writer_done;
    _Atomic uint64_t last_pub;
    _Atomic int stop_noise;            /* stress: the spinner ends */
};

static int failed;

static void ok(const char *what) { printf("  ok:   %s\n", what); }
static void bad(const char *what) { printf("  FAIL: %s\n", what); failed = 1; }

static void sleep_ms(long ms)
{
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
    }
}

/* ---- the stress run's processors: set in the parent before it forks (pin 0: not pinned) ---- */
static int pin, cpu_w, cpu_r;

/* the two processors, as H11 chooses them (tests/host/test_handover.c): of five or more this process may run
   on, the third and the fifth (different cores whether a core's two threads are numbered next to each other
   or half the count apart, and not the first two); else the first and the last.
   0 if there are not two. */
static int choose_cpus(int *w, int *r)
{
    int cpu[64], cnt = 0;
#if defined(__QNX__)
    for (int c = 0; c < (int)_syspage_ptr->num_cpu && c < 32; c++) cpu[cnt++] = c;
#elif defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof set, &set) == 0)
        for (size_t c = 0; c < CPU_SETSIZE && cnt < 64; c++)
            if (CPU_ISSET(c, &set)) cpu[cnt++] = (int)c;
#endif
    if (cnt < 2) return 0;
    *w = cpu[cnt >= 5 ? 2 : 0];
    *r = cpu[cnt >= 5 ? 4 : cnt - 1];
    return 1;
}

/* asks for the calling process (one thread) to run on processor c only; 0, or -1 */
static int pin_self(int c)
{
#if defined(__QNX__)
    return ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << c)) == -1 ? -1 : 0;
#elif defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET((size_t)c, &set);
    return sched_setaffinity(0, sizeof set, &set);
#else
    (void)c;
    return -1;
#endif
}

/* the reader and the spinner on the reader's processor, both round-robin at the priority they have (the
   build for the target sets it; POSIX's SCHED_RR), for the two to take turns there: the test needs the
   reader stopped in the middle of copies. 0, or -1 */
static int pin_reader_side(void)
{
    if (pin_self(cpu_r) != 0) return -1;
#if defined(__QNX__)
    struct sched_param sp;
    int pol;
    if (pthread_getschedparam(pthread_self(), &pol, &sp) != 0) return -1;
    if (pthread_setschedparam(pthread_self(), SCHED_RR, &sp) != 0) return -1;
#endif
    return 0;
}

/* the spinner process (stress, pinned): spins on the reader's processor until told to end, or until its
   parent is gone */
static int spinner(const struct ctl *c, pid_t parent)
{
    volatile uint64_t x = 0;
    if (pin_reader_side() != 0) {
        perror("spinner: processor");
        return 2;
    }
    while (!atomic_load_explicit(&c->stop_noise, memory_order_relaxed)) {
        x = x + 1;
        if ((x & 0xfffffu) == 0 && getppid() != parent) break;
    }
    return 0;
}

/* the payload of publication p: every field and table entry from p and its place, all finite; t_obs before
   the release tick's time (release tick p) and increasing with p */
static void fill(struct fs_reflex *R, uint64_t p, int half)
{
    double b = (double)p;
    memset(R, 0, half ? sizeof *R / 2 : sizeof *R);
    R->t_obs = b * FS_DT - 0.5 * FS_DT;
    R->kappa = 0.001 * (double)(p % 7);
    R->mu = 0.5 + 0.01 * (double)(p % 11);
    R->n = 1 + (int)(p % FS_RX_MAXN);
    R->has_o = (int)(p & 1);
    R->has_ov = (int)((p >> 1) & 1);
    R->has_known = (int)((p >> 2) & 1);
    R->has_model = (int)((p >> 3) & 1);
    R->n_futures = (int)(p % 1000);
    R->n_samples = (int)(p % 5000);
    R->ov = b;
    for (int j = 0; j < FS_RX_MAXN; j++) {
        R->s_plan[j] = b + j * 1e-3;
        R->psi_plan[j] = b * 1e-6 + j;
        R->v_plan[j] = b + 2.0 * j;
        R->epsi_plan[j] = -b + j;
        R->known[j][0] = b + 0.5 * j;
        R->known[j][1] = b - 0.5 * j;
    }
    if (half) return;                  /* the caller stops here (the rest of the struct is left as it was) */
    for (int j = 0; j < FS_RX_MAXN; j++)
        for (int z = 0; z < FS_ZE; z++) {
            R->thr_s[j][z] = b + j + z * 1e-2;
            R->thr_o[j][z] = b - j - z * 1e-2;
        }
    for (int i = 0; i < FS_RX_NW; i++) {
        R->W[i][0] = b * 1e-3 + i;
        R->W[i][1] = b * 1e-3 - i;
    }
    for (int i = 0; i < FS_NF; i++) {
        R->mu_z[i] = b + i;
        R->sd[i] = 1.0 + i;
        R->lo[i] = -1.0 - i;
        R->hi[i] = 1.0 + i;
    }
    R->ylo[0] = -b;
    R->ylo[1] = -2 * b;
    R->yhi[0] = b;
    R->yhi[1] = 2 * b;
}

static struct fs_reflex want;          /* the reader's expected payload */

static int same_as(const struct fs_reflex *R, uint64_t p)
{
    fill(&want, p, 0);
    return memcmp(&want, R, sizeof want) == 0;
}

static struct fs_ho_writer ho_w;         /* the writer's own memory (PLAN.md decision 68) */

static void publish(struct fs_ho *h, uint64_t p)
{
    int slot = fs_ho_next_slot(h, 0);
    struct fs_reflex *R = fs_ho_begin(h, &ho_w, slot);
    fill(R, p, 0);
    fs_ho_end(h, &ho_w, slot, p, (int)p);
    fs_ho_publish(h, slot, p);
}

/* the reader process: polls until told to finish; returns its exit status */
static struct fs_ho_reader rd;

static int reader(int mode, uint64_t n)
{
    const struct fs_ho *h = fs_shm_open_ro(HO_NAME, sizeof *h, 5000);
    const struct ctl *c = fs_shm_open_ro(CTL_NAME, sizeof *c, 5000);
    if (!h || !c) {
        perror("reader: open");
        return 2;
    }
    if (mode == 0 && pin && pin_reader_side() != 0) {
        perror("reader: processor");
        return 2;
    }
    fs_ho_reader_init(&rd);
    uint64_t last = 0, wrong = 0, backwards = 0, polls = 0;
    uint64_t snap_last = 0, snap_rej = 0, snap_adopted = 0;
    int snapped = 0;
    struct timespec done_at = {0, 0};  /* when the writer was seen done: the reader then has 3 s (a bound, not a time) */
    for (;;) {
        const struct fs_reflex *R;
        int r = fs_ho_poll(&rd, h, INT_MAX, 1e9, &R);
        polls++;
        if (r == FS_HO_ADOPTED) {
            uint64_t p = rd.copy[rd.cur].body.pubno;
            if (!same_as(R, p)) wrong++;
            if (p <= last) backwards++;
            last = p;
        }
        uint64_t rej = 0;
        for (int i = 0; i < FS_HO_R_COUNT; i++) rej += rd.rejected[i];
        int ph = atomic_load_explicit(&c->phase, memory_order_acquire);
        if (ph >= 1 && !snapped) {
            snapped = 1;
            snap_last = last;
            snap_rej = rej;
            snap_adopted = rd.adopted;
        }
        if (mode == 0 && atomic_load_explicit(&c->writer_done, memory_order_acquire)) {
            if (last == atomic_load_explicit(&c->last_pub, memory_order_acquire)) break;
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (done_at.tv_sec == 0) done_at = now;
            else if (now.tv_sec - done_at.tv_sec > 3) break;
        }
        if (mode != 0 && ph >= 2 && last == 11) break;
        if (mode != 0 && ph >= 3) break;      /* the parent gave up waiting */
    }
    uint64_t rej = 0;
    for (int i = 0; i < FS_HO_R_COUNT; i++) rej += rd.rejected[i];
    printf("reader: %llu polls, %llu adopted, last %llu; rejected %llu (header %llu, odd %llu, torn %llu, pubno %llu, "
           "checksum %llu, magic %llu, size %llu, nonfinite %llu, time %llu)\n",
           (unsigned long long)polls, (unsigned long long)rd.adopted, (unsigned long long)last,
           (unsigned long long)rej, (unsigned long long)rd.rejected[FS_HO_R_HEADER],
           (unsigned long long)rd.rejected[FS_HO_R_ODD], (unsigned long long)rd.rejected[FS_HO_R_TORN],
           (unsigned long long)rd.rejected[FS_HO_R_PUBNO], (unsigned long long)rd.rejected[FS_HO_R_CHECKSUM],
           (unsigned long long)rd.rejected[FS_HO_R_MAGIC], (unsigned long long)rd.rejected[FS_HO_R_SIZE],
           (unsigned long long)rd.rejected[FS_HO_R_NONFINITE], (unsigned long long)rd.rejected[FS_HO_R_TIME]);
    int st = 0;
    if (wrong) {
        printf("  FAIL: reader: %llu adopted copies were not exactly their publication (torn)\n", (unsigned long long)wrong);
        st = 1;
    } else {
        printf("  ok:   reader: every adopted copy was exactly its publication\n");
    }
    if (backwards) {
        printf("  FAIL: reader: %llu adoptions of a publication not newer than the one in use\n", (unsigned long long)backwards);
        st = 1;
    }
    if (mode == 0) {
        if (rd.adopted > 0 && last == n) printf("  ok:   reader: adopted %llu, the last (%llu) among them\n",
                                                 (unsigned long long)rd.adopted, (unsigned long long)n);
        else {
            printf("  FAIL: reader: adopted %llu, last %llu of %llu\n", (unsigned long long)rd.adopted,
                   (unsigned long long)last, (unsigned long long)n);
            st = 1;
        }
        /* the concurrency was exercised: copies caught while the writer was writing the slot (H11's check) */
        uint64_t caught = rd.rejected[FS_HO_R_ODD] + rd.rejected[FS_HO_R_TORN];
        if (caught >= 1)
            printf("  ok:   reader: %llu copies rejected because the writer was writing the slot (odd or torn): the "
                   "concurrency was exercised\n", (unsigned long long)caught);
        else {
            printf("  FAIL: reader: no copy was caught while the writer was writing the slot (odd 0, torn 0): the "
                   "concurrency was not exercised\n");
            st = 1;
        }
        /* the writer's data never fail these; a torn copy past the sequence check would fail the checksum */
        uint64_t never = rd.rejected[FS_HO_R_HEADER] + rd.rejected[FS_HO_R_CHECKSUM] + rd.rejected[FS_HO_R_MAGIC] +
                         rd.rejected[FS_HO_R_SIZE] + rd.rejected[FS_HO_R_NONFINITE] + rd.rejected[FS_HO_R_TIME];
        if (never == 0)
            printf("  ok:   reader: no copy rejected for its header, checksum, magic, size, finiteness or time\n");
        else {
            printf("  FAIL: reader: %llu copies rejected for a reason the writer's data and an intact sequence check "
                   "never give (header %llu, checksum %llu, magic %llu, size %llu, nonfinite %llu, time %llu)\n",
                   (unsigned long long)never, (unsigned long long)rd.rejected[FS_HO_R_HEADER],
                   (unsigned long long)rd.rejected[FS_HO_R_CHECKSUM], (unsigned long long)rd.rejected[FS_HO_R_MAGIC],
                   (unsigned long long)rd.rejected[FS_HO_R_SIZE], (unsigned long long)rd.rejected[FS_HO_R_NONFINITE],
                   (unsigned long long)rd.rejected[FS_HO_R_TIME]);
            st = 1;
        }
        /* the header moved on between its load and the slot's (the slot already holds a later publication): a
           race, as H11, not decided */
        printf("  info: reader: copies of a slot already written again (pubno): %llu\n",
               (unsigned long long)rd.rejected[FS_HO_R_PUBNO]);
    } else {
        if (snapped && snap_last == 10 && snap_rej == 0 && snap_adopted > 0)
            printf("  ok:   reader: while the 11th was half written: the 10th in use, nothing rejected\n");
        else {
            printf("  FAIL: reader: while the 11th was half written: in use %llu, rejected %llu, adopted %llu\n",
                   (unsigned long long)snap_last, (unsigned long long)snap_rej, (unsigned long long)snap_adopted);
            st = 1;
        }
        if (last == 11 && rej == 0) printf("  ok:   reader: the 11th adopted once complete, nothing rejected\n");
        else {
            printf("  FAIL: reader: at the end in use %llu, rejected %llu\n", (unsigned long long)last, (unsigned long long)rej);
            st = 1;
        }
    }
    fflush(stdout);
    return st;
}

static int wait_child(pid_t pid, int *sig)
{
    int status;
    while (waitpid(pid, &status, 0) == -1)
        if (errno != EINTR) return -1;
    *sig = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: ho_test stress N | kill | delay\n");
        return 2;
    }
    int mode = strcmp(argv[1], "stress") == 0 ? 0 : strcmp(argv[1], "kill") == 0 ? 1 : strcmp(argv[1], "delay") == 0 ? 2 : -1;
    uint64_t n = argc > 2 ? strtoull(argv[2], NULL, 10) : 300000;
    if (mode < 0 || n < 20) {
        fprintf(stderr, "usage: ho_test stress N | kill | delay\n");
        return 2;
    }
    struct fs_ho *h = fs_shm_create(HO_NAME, sizeof *h);
    struct ctl *c = fs_shm_create(CTL_NAME, sizeof *c);
    if (!h || !c) {
        perror("create");
        return 2;
    }
    if (mode == 0) pin = choose_cpus(&cpu_w, &cpu_r);
    fflush(stdout);
    pid_t rp = fork();
    if (rp == 0) _exit(reader(mode, n));
    if (rp < 0) {
        perror("fork");
        return 2;
    }
    /* stress: the spinner on the reader's processor, and the writer (this process) on another */
    pid_t sp = -1, me = getpid();
    if (pin) {
        sp = fork();
        if (sp == 0) _exit(spinner(c, me));
        if (sp < 0) {
            perror("fork");
            return 2;
        }
        if (pin_self(cpu_w) != 0) bad("the writer could not be pinned to its processor");
    }
    sleep_ms(100);                     /* the reader has mapped the objects */
    int sig = 0, rs, reaped = 0;
    if (mode == 0) {
        if (pin)
            printf("stress: %llu publications (writer on processor %d, reader with a spinner on %d)\n",
                   (unsigned long long)n, cpu_w, cpu_r);
        else
            printf("stress: %llu publications (not pinned)\n", (unsigned long long)n);
        fflush(stdout);
        for (uint64_t p = 1; p <= n; p++) publish(h, p);
        atomic_store_explicit(&c->last_pub, n, memory_order_release);
        atomic_store_explicit(&c->writer_done, 1, memory_order_release);
        if (pin) {
            /* the spinner ends once the reader has */
            rs = wait_child(rp, &sig);
            reaped = 1;
            atomic_store_explicit(&c->stop_noise, 1, memory_order_release);
            if (wait_child(sp, &sig) != 0) bad("the spinner could not be pinned to the reader's processor, or did not end");
        }
    } else {
        printf("%s: 10 publications, then the 11th %s in the middle of its write\n", argv[1],
               mode == 1 ? "killed" : "stopped for 300 ms");
        fflush(stdout);
        pid_t wp = fork();
        if (wp == 0) {
            for (uint64_t p = 1; p <= 10; p++) {
                publish(h, p);
                sleep_ms(5);
            }
            sleep_ms(50);              /* the reader has adopted the 10th */
            int slot = fs_ho_next_slot(h, 0);
            struct fs_reflex *R = fs_ho_begin(h, &ho_w, slot);
            fill(R, 11, 1);            /* half of it */
            /* and half of the slot's words, as fs_ho_end stores them, before the writer stops */
            static struct fs_ho_body nb;
            memset(&nb, 0, sizeof nb);
            nb.pubno = 11;
            nb.magic = FS_HO_MAGIC;
            nb.version = FS_HO_VERSION;
            nb.size = (uint32_t)sizeof(struct fs_reflex);
            nb.release_tick = 11;
            nb.rx = *R;
            fs_words_store(h->slot[slot].body, &nb, 8 * (FS_WORDS(struct fs_ho_body) / 2));
            if (mode == 1) raise(SIGKILL);
            sleep_ms(300);
            fill(R, 11, 0);
            fs_ho_end(h, &ho_w, slot, 11, 11);
            fs_ho_publish(h, slot, 11);
            _exit(0);
        }
        if (mode == 1) {
            rs = wait_child(wp, &sig);
            if (sig == SIGKILL) ok("writer killed in the middle of the 11th write");
            else bad("the writer was not killed in the middle of its write");
            sleep_ms(300);
        } else {
            sleep_ms(250);             /* the writer is in its 300 ms stop */
        }
        uint64_t hdr = atomic_load_explicit(&h->header, memory_order_acquire);
        int odd = 0;
        for (int s = 0; s < FS_HO_SLOTS; s++)
            odd += (int)(atomic_load_explicit(&h->slot[s].seq, memory_order_acquire) & 1);
        if (hdr >> 2 == 10) ok("the header still names the 10th publication");
        else bad("the header names another publication than the 10th during the 11th's write");
        if (odd == 1) ok("the half-written slot's sequence word is odd, and only its");
        else bad("not exactly one slot with an odd sequence word during the write");
        atomic_store_explicit(&c->phase, 1, memory_order_release);
        sleep_ms(100);
        if (mode == 1) {
            /* the restarted writer knows only the shared object */
            pid_t w2 = fork();
            if (w2 == 0) {
                uint64_t p = fs_ho_last_pubno(h) + 1;
                publish(h, p);
                _exit(p == 11 ? 0 : 1);
            }
            rs = wait_child(w2, &sig);
            if (rs == 0) ok("a restarted writer went on from the shared object with the 11th");
            else bad("the restarted writer did not go on with the 11th");
        } else {
            rs = wait_child(wp, &sig);
            if (rs == 0) ok("the stopped writer completed and published the 11th");
            else bad("the stopped writer did not complete");
        }
        atomic_store_explicit(&c->phase, 2, memory_order_release);
        /* the reader ends when it has adopted the 11th; it is given 5 s (a child collected here is not
           waited for again below) */
        for (int i = 0; i < 50; i++) {
            int status;
            if (waitpid(rp, &status, WNOHANG) == rp) {
                reaped = 1;
                rs = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
                break;
            }
            sleep_ms(100);
        }
        atomic_store_explicit(&c->phase, 3, memory_order_release);
    }
    if (!reaped) rs = wait_child(rp, &sig);
    if (rs != 0) failed = 1;
    shm_unlink(HO_NAME);
    shm_unlink(CTL_NAME);
    printf("%s\n", failed ? "ho_test FAIL" : "ho_test PASS");
    return failed ? 1 : 0;
}
