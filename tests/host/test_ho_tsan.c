/*
 * The reflex handover under ThreadSanitizer (PLAN.md decision 68). A writer publishes reflexes through
 * fs_ho_begin, fs_ho_end and fs_ho_publish while a reader thread polls with fs_ho_poll, as foresight's AI and loop
 * do through the AI's shared object. In two arrangements, one after the other: as in step mode, one writer thread
 * does all three; as in real-time mode (fs_ai.c's rt_cycle_fore and fit_main), the writer's main thread begins the
 * slot and hands the fill and fs_ho_end to a fit thread (a mutex and a condition variable), waits for it (an
 * atomic, acquire) and then publishes. Built with -fsanitize=thread and no other sanitizer (make tsan-test), so that
 * any access to the shared object that is neither atomic nor ordered by happens-before is reported: C11 leaves such
 * a data race undefined, whatever the sequence word and the checksum would catch afterwards. ThreadSanitizer does
 * not model atomic_thread_fence; a record whose data are all atomic words has nothing for it to report either way.
 *
 * Every reflex the reader adopts must be whole: each of its numbers from the publication its first number names.
 *
 *   test_ho_tsan [-n publications]       (default 20000, in each arrangement)
 *
 * Prints the counts of each arrangement; exit 0 if in each the reader adopted at least one reflex and every one it
 * adopted was whole, 1 if not. ThreadSanitizer makes the exit status 66 when it has reported a race (tests/host/test_ho_tsan.sh).
 */
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "handover.h"

static struct fs_ho ho;                /* the shared object's handover, as in the AI's object */
static struct fs_ho_writer hw;         /* the writer's private memory */
static struct fs_ho_reader rd;         /* the reader's */
static _Atomic int writer_done;
static uint64_t n_pub = 20000;
static uint64_t adopted, whole, torn, rejected, notyet, none_seen;

/* the real-time arrangement: the fit thread's job, handed over as fs_ai.c hands it (fit_mu, fit_go, fit_fin) */
static pthread_mutex_t fit_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t fit_go = PTHREAD_COND_INITIALIZER;
static uint64_t fit_req;               /* jobs handed over (under fit_mu); 0: none; UINT64_MAX: end */
static _Atomic uint64_t fit_fin;       /* the last job done */
static struct fs_reflex *fit_R;
static int fit_slot;

/* publication p: n rows, and every number p (a whole reflex has nothing else) */
static int rows(uint64_t p)
{
    return 1 + (int)(p % FS_RX_MAXN);
}

static void fill(struct fs_reflex *R, uint64_t p)
{
    memset(R, 0, sizeof *R);
    const double x = (double)p;
    R->t_obs = 0.1 * x;
    R->kappa = x;
    R->mu = x;
    R->n = rows(p);
    for (int j = 0; j < R->n; j++) {
        R->s_plan[j] = R->psi_plan[j] = R->v_plan[j] = R->epsi_plan[j] = x;
        for (int z = 0; z < FS_ZE; z++) R->thr_s[j][z] = x;
    }
}

static int is_whole(const struct fs_reflex *R, uint64_t p)
{
    const double x = (double)p;
    if (R->kappa != x || R->mu != x || R->t_obs != 0.1 * x || R->n != rows(p)) return 0;
    for (int j = 0; j < R->n; j++) {
        if (R->s_plan[j] != x || R->psi_plan[j] != x || R->v_plan[j] != x || R->epsi_plan[j] != x) return 0;
        for (int z = 0; z < FS_ZE; z++)
            if (R->thr_s[j][z] != x) return 0;
    }
    return 1;
}

static void *writer(void *arg)
{
    (void)arg;
    for (uint64_t p = 1; p <= n_pub; p++) {
        int s = fs_ho_next_slot(&ho, 0);
        struct fs_reflex *R = fs_ho_begin(&ho, &hw, s);
        fill(R, p);
        /* release tick 100 p + 100: its time, 0.1 p + 0.1 s, is after the observation's */
        fs_ho_end(&ho, &hw, s, p, (int)(100 * p + 100));
        fs_ho_publish(&ho, s, p);
    }
    atomic_store_explicit(&writer_done, 1, memory_order_release);
    return NULL;
}

/* real-time arrangement: the fit thread fills the reflex and completes the slot (fs_ho_end) */
static void *fit_main(void *arg)
{
    uint64_t seen = 0;
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&fit_mu);
        while (fit_req == seen) pthread_cond_wait(&fit_go, &fit_mu);
        seen = fit_req;
        pthread_mutex_unlock(&fit_mu);
        if (seen == UINT64_MAX) return NULL;
        fill(fit_R, seen);
        fs_ho_end(&ho, &hw, fit_slot, seen, (int)(100 * seen + 100));
        atomic_store_explicit(&fit_fin, seen, memory_order_release);
    }
}

/* real-time arrangement: the AI's main thread begins each slot, hands the rest to the fit thread, waits for it
   and publishes */
static void *writer_rt(void *arg)
{
    (void)arg;
    pthread_t tf;
    if (pthread_create(&tf, NULL, fit_main, NULL) != 0) {
        perror("pthread_create");
        exit(2);
    }
    for (uint64_t p = 1; p <= n_pub; p++) {
        int s = fs_ho_next_slot(&ho, 0);
        fit_R = fs_ho_begin(&ho, &hw, s);
        fit_slot = s;
        pthread_mutex_lock(&fit_mu);
        fit_req = p;
        pthread_cond_signal(&fit_go);
        pthread_mutex_unlock(&fit_mu);
        while (atomic_load_explicit(&fit_fin, memory_order_acquire) != p) sched_yield();
        fs_ho_publish(&ho, s, p);
    }
    pthread_mutex_lock(&fit_mu);
    fit_req = UINT64_MAX;
    pthread_cond_signal(&fit_go);
    pthread_mutex_unlock(&fit_mu);
    pthread_join(tf, NULL);
    atomic_store_explicit(&writer_done, 1, memory_order_release);
    return NULL;
}

static void *reader(void *arg)
{
    (void)arg;
    fs_ho_reader_init(&rd);
    for (;;) {
        int done = atomic_load_explicit(&writer_done, memory_order_acquire);
        const struct fs_reflex *R = NULL;
        int rc = fs_ho_poll(&rd, &ho, INT_MAX, 1e9, &R);
        if (rc == FS_HO_ADOPTED) {
            adopted++;
            uint64_t p = rd.seen >> 2;
            if (R && is_whole(R, p)) whole++;
            else torn++;
        } else if (rc == FS_HO_REJECTED) {
            rejected++;
        } else if (rc == FS_HO_NOT_YET) {
            notyet++;
        } else {
            none_seen++;
        }
        if (done && rc == FS_HO_NONE) break;
    }
    return NULL;
}

/* one arrangement: a fresh handover, the reader and the writer; 1 if every adopted reflex was whole */
static int arrangement(const char *name, void *(*wfun)(void *))
{
    memset(&ho, 0, sizeof ho);
    memset(&hw, 0, sizeof hw);
    atomic_store_explicit(&writer_done, 0, memory_order_relaxed);
    atomic_store_explicit(&fit_fin, 0, memory_order_relaxed);
    fit_req = 0;
    adopted = whole = torn = rejected = notyet = none_seen = 0;
    pthread_t tw, tr;
    if (pthread_create(&tr, NULL, reader, NULL) != 0 || pthread_create(&tw, NULL, wfun, NULL) != 0) {
        perror("pthread_create");
        exit(2);
    }
    pthread_join(tw, NULL);
    pthread_join(tr, NULL);
    printf("test_ho_tsan: %s: %llu publications; the reader adopted %llu (%llu whole, %llu not whole), rejected %llu, "
           "%llu not yet released, %llu polls with nothing new\n", name,
           (unsigned long long)n_pub, (unsigned long long)adopted, (unsigned long long)whole,
           (unsigned long long)torn, (unsigned long long)rejected, (unsigned long long)notyet,
           (unsigned long long)none_seen);
    return adopted > 0 && torn == 0;
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            n_pub = strtoull(argv[++i], NULL, 10);
        } else {
            fprintf(stderr, "usage: test_ho_tsan [-n publications]\n");
            return 2;
        }
    }
    int ok = arrangement("one writer thread (step mode)", writer);
    ok &= arrangement("begin on the main thread, fill and end on a fit thread (real-time mode)", writer_rt);
    printf("test_ho_tsan: %s\n", ok ? "every adopted reflex whole, in both arrangements" : "FAIL");
    return ok ? 0 : 1;
}
