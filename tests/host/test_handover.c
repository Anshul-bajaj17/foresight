/*
 * H11 (PLAN.md 9.1): the reflex handover (PLAN.md 3, src/common/handover.h) on the host, with the real slot
 * type (struct fs_reflex as the payload).
 *
 *   a. Stress: a writer thread makes N publications (-n N, default 10,000,000) into one struct fs_ho in
 *      ordinary memory while a reader thread polls it without pause (k = INT_MAX, t = 1e9). Each payload is
 *      filled whole from its publication number p: every double a distinct exact value from p and its
 *      place, the sizes and flags from p, t_obs increasing with p and before the release tick's time
 *      (release tick p). Every adopted copy must be exactly one publication (every byte the writer wrote),
 *      the adopted numbers must increase, the last publication must be adopted, no copy may fail a check
 *      that only a torn copy could fail past the sequence check (checksum) or that the writer's data never
 *      fail (header, magic, size, finiteness, time), and torn or odd copies must have been rejected at
 *      least once: the concurrency was exercised. To make sure the reader is caught in the middle of
 *      copies whatever the machine's load, a third thread spins on the reader's processor (both pinned to
 *      it, the writer to another): the scheduler then stops the reader at arbitrary points, inside its
 *      copies too, for whole time slices while the writer goes on (timing only; nothing in the code under
 *      test). The writer checks on its side that it never begins the slot the header names nor changes it
 *      during a write (D5) and that the header changes only in fs_ho_publish (D1).
 *   b. A writer stopped in the middle of a write, and one stopped between fs_ho_end and fs_ho_publish:
 *      the header still names the previous publication (the same word), the half-written slot's sequence
 *      word is odd (the writer stopped in the middle of fs_ho_end's copy: the first half of the slot's words
 *      are the new publication's, the rest an older one's), the reader adopts nothing new and rejects nothing (and a reader started then adopts
 *      the previous publication); a restarted writer, from the shared object alone (fs_ho_last_pubno,
 *      fs_ho_next_slot), publishes the next one into the slot left odd, which is adopted.
 *   c. Malformed slots: each rejected with its own reason, the reflex in use unchanged byte for byte, the
 *      checksum recomputed where needed so that only the intended check can catch it; the places the loop
 *      does not read (rows from n on, the tables a flag switches off) are not checked for finiteness. A
 *      case that fs_ho_poll judges wrongly also prints "c verdict: <case>: <what it did>, expected <what>".
 *   d. The release tick: FS_HO_NOT_YET before it with nothing marked; adopted in it (counted at release),
 *      or after it (not counted).
 *   e. The private copy: the adopted reflex lies in the reader's memory, and garbage written over every
 *      shared slot leaves it unchanged (D4).
 *   f. The next slot: for every header state and 0 or 1 pending, never the named slot nor a pending one;
 *      the writer goes through the other two in turn and leaves the named slot untouched (D5).
 *   g. The header's order: the header names the previous publication during a write and between fs_ho_end
 *      and fs_ho_publish; fs_ho_end completes the slot (sequence word even, the fields, the checksum) (D1).
 *   And the checksum against one written here from handover.h's description: FNV-1a over the body's 64-bit
 *   words in four lanes (word i into lane i % 4, each lane from FNV's offset basis), each lane finished
 *   with splitmix64's mixer, the four results combined by FNV-1a over them as words.
 *
 *   test_handover [-n N]
 */
#define _GNU_SOURCE                    /* pthread_setaffinity_np, for the stress run's pinning */
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fs_sched.h"
#include "handover.h"
#include "test.h"

#define DEFAULT_N 10000000ull

static _Alignas(64) struct fs_ho ho;   /* the shared object of tests b to g */
static struct fs_ho_reader rd, rd2;
static struct fs_ho_writer ho_w;         /* the writer's own memory (PLAN.md decision 68) */
static struct fs_reflex scratch;       /* written instead when fs_ho_begin gives no payload */
static struct fs_reflex tmp;

/* ---- the payload of publication p ---- */

static double t_obs_of(uint64_t p)
{
    return ((double)p - 0.5) * FS_DT;  /* before the release tick's time p * DT, increasing with p */
}

static int n_of(uint64_t p) { return 1 + (int)(p % FS_RX_MAXN); }

/* Every double but t_obs, in a fixed order, as runs of consecutive doubles: OP(x, len) for each. */
#define EACH_RUN(R, OP)                                                                           \
    do {                                                                                          \
        OP(&(R)->kappa, 1);                                                                       \
        OP(&(R)->mu, 1);                                                                          \
        OP(&(R)->ov, 1);                                                                          \
        OP((R)->s_plan, FS_RX_MAXN);                                                              \
        OP((R)->psi_plan, FS_RX_MAXN);                                                            \
        OP((R)->v_plan, FS_RX_MAXN);                                                              \
        OP((R)->epsi_plan, FS_RX_MAXN);                                                           \
        for (int j_ = 0; j_ < FS_RX_MAXN; j_++) OP((R)->known[j_], 2);                            \
        for (int j_ = 0; j_ < FS_RX_MAXN; j_++) OP((R)->thr_s[j_], FS_ZE);                        \
        for (int j_ = 0; j_ < FS_RX_MAXN; j_++) OP((R)->thr_o[j_], FS_ZE);                        \
        for (int j_ = 0; j_ < FS_RX_NW; j_++) OP((R)->W[j_], 2);                                  \
        OP((R)->mu_z, FS_NF);                                                                     \
        OP((R)->sd, FS_NF);                                                                       \
        OP((R)->lo, FS_NF);                                                                       \
        OP((R)->hi, FS_NF);                                                                       \
        OP((R)->ylo, 2);                                                                          \
        OP((R)->yhi, 2);                                                                          \
    } while (0)

/* the double at place i of publication p is p * 2^15 + i: exact, finite, distinct for every (p, i)
   (fewer than 2^15 places; p < 2^37) */
static void set_run(double *x, int len, double base, int *i)
{
    double v = base + (double)*i;      /* v += 1 stays exact: integers below 2^53 */
    for (int z = 0; z < len; z++) {
        x[z] = v;
        v += 1.0;
    }
    *i += len;
}

static long cmp_run(const double *x, int len, double base, int *i)
{
    double v = base + (double)*i;
    long bad = 0;
    for (int z = 0; z < len; z++) {
        bad += x[z] != v;
        v += 1.0;
    }
    *i += len;
    return bad;
}

#define SET_(x, len) set_run((x), (len), base, &i_)
#define CMP_(x, len) (bad += cmp_run((x), (len), base, &i_))

static void fill(struct fs_reflex *R, uint64_t p)
{
    const double base = (double)(int64_t)(p << 15);
    int i_ = 0;
    R->t_obs = t_obs_of(p);
    R->n = n_of(p);
    R->has_o = (int)(p & 1u);
    R->has_ov = (int)((p >> 1) & 1u);
    R->has_known = (int)((p >> 2) & 1u);
    R->has_model = (int)((p >> 3) & 1u);
    R->n_futures = (int)(p % 1000u);
    R->n_samples = (int)(p % 99991u);
    EACH_RUN(R, SET_);
}

/* how many fields of R differ from publication p's */
static long diff(const struct fs_reflex *R, uint64_t p)
{
    const double base = (double)(int64_t)(p << 15);
    int i_ = 0;
    long bad = 0;
    bad += R->t_obs != t_obs_of(p);
    bad += R->n != n_of(p);
    bad += R->has_o != (int)(p & 1u);
    bad += R->has_ov != (int)((p >> 1) & 1u);
    bad += R->has_known != (int)((p >> 2) & 1u);
    bad += R->has_model != (int)((p >> 3) & 1u);
    bad += R->n_futures != (int)(p % 1000u);
    bad += R->n_samples != (int)(p % 99991u);
    EACH_RUN(R, CMP_);
    return bad;
}

/* ---- the checksum as handover.h describes it, written here independently ---- */

#define FNV_BASIS UINT64_C(0xcbf29ce484222325)
#define FNV_PRIME UINT64_C(0x100000001b3)

static uint64_t splitmix_mix(uint64_t z)
{
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}

static uint64_t ref_checksum(const struct fs_ho_body *b)
{
    const unsigned char *q = (const unsigned char *)b;
    uint64_t lane[4] = {FNV_BASIS, FNV_BASIS, FNV_BASIS, FNV_BASIS}, h = FNV_BASIS;
    for (size_t i = 0; i < sizeof *b / 8; i++) {
        uint64_t w;
        memcpy(&w, q + 8 * i, 8);
        lane[i % 4] = (lane[i % 4] ^ w) * FNV_PRIME;
    }
    for (int l = 0; l < 4; l++) h = (h ^ splitmix_mix(lane[l])) * FNV_PRIME;
    return h;
}

/* ---- helpers for the single-threaded tests ---- */

static void ho_reset(struct fs_ho *h) { memset(h, 0, sizeof *h); }

static uint64_t header(const struct fs_ho *h) { return atomic_load_explicit(&h->header, memory_order_acquire); }

static uint64_t seq_of(const struct fs_ho *h, int s)
{
    return atomic_load_explicit(&h->slot[s].seq, memory_order_acquire);
}

static int slot_ok(int s) { return s >= 0 && s < FS_HO_SLOTS; }

/* writes publication p into the next slot (pending: complete publications not yet named), complete and
   not named; returns the slot */
static int write_pub(struct fs_ho *h, uint64_t p, int rt, int pending)
{
    int s = fs_ho_next_slot(h, pending);
    T_CHECK(slot_ok(s));
    if (!slot_ok(s)) s = 0;
    struct fs_reflex *R = fs_ho_begin(h, &ho_w, s);
    T_CHECK(R == &ho_w.body.rx);                    /* the payload is filled in the writer's own memory */
    fill(R ? R : &scratch, p);
    fs_ho_end(h, &ho_w, s, p, rt);
    return s;
}

static int publish(struct fs_ho *h, uint64_t p, int rt)
{
    int s = write_pub(h, p, rt, 0);
    fs_ho_publish(h, s, p);
    return s;
}

static int poll_at(struct fs_ho_reader *r, int k, const struct fs_reflex **out)
{
    *out = NULL;
    return fs_ho_poll(r, &ho, k, fs_tick_time(k), out);
}

struct counts {
    uint64_t seen, adopted, at_release, rejected[FS_HO_R_COUNT];
    int last_reject;
};

static struct counts counts_of(const struct fs_ho_reader *r)
{
    struct counts c;
    c.seen = r->seen;
    c.adopted = r->adopted;
    c.at_release = r->at_release;
    memcpy(c.rejected, r->rejected, sizeof c.rejected);
    c.last_reject = r->last_reject;
    return c;
}

static int same_counts(const struct counts *a, const struct counts *b)
{
    return a->seen == b->seen && a->adopted == b->adopted && a->at_release == b->at_release &&
           memcmp(a->rejected, b->rejected, sizeof a->rejected) == 0 && a->last_reject == b->last_reject;
}

static int in_range(const void *p, size_t n, const void *lo, size_t len)
{
    const char *a = p, *b = lo;
    return a >= b && a + n <= b + len;
}

static int overlaps(const void *p, size_t n, const void *lo, size_t len)
{
    const char *a = p, *b = lo;
    return a < b + len && b < a + n;
}

/* ---- the checksum ---- */

static unsigned long n_cks;

static void test_checksum(void)
{
    static struct fs_ho_body b;
    uint64_t x = UINT64_C(0x9E3779B97F4A7C15);
    t_context[0] = '\0';
    memset(&b, 0, sizeof b);
    b.pubno = 7;
    b.magic = FS_HO_MAGIC;
    b.version = FS_HO_VERSION;
    b.size = (uint32_t)sizeof b.rx;
    b.release_tick = 7;
    fill(&b.rx, 7);
    snprintf(t_context, sizeof t_context, "checksum of publication 7");
    uint64_t c0 = fs_ho_checksum(&b);
    T_CHECK(c0 == ref_checksum(&b));
    /* any one byte changed changes it (every byte of the body's head and tail, every 61st between) */
    size_t same = 0, first = 0;
    for (size_t i = 0; i < sizeof b; i += (i < 64 || i + 64 >= sizeof b) ? 1u : 61u) {
        unsigned char *q = (unsigned char *)&b;
        q[i] ^= 0x10;
        if (fs_ho_checksum(&b) == c0 && same++ == 0) first = i;
        q[i] ^= 0x10;
        n_cks++;
    }
    snprintf(t_context, sizeof t_context, "checksum: %zu of %lu bytes changed one at a time left it unchanged (the first %zu)",
             same, n_cks, first);
    T_CHECK(same == 0);
    /* bodies of random bytes */
    for (int k = 0; k < 4; k++) {
        unsigned char *q = (unsigned char *)&b;
        for (size_t i = 0; i < sizeof b; i++) {
            x ^= x >> 12;
            x ^= x << 25;
            x ^= x >> 27;
            q[i] = (unsigned char)((x * UINT64_C(2685821657736338717)) >> 56);
        }
        snprintf(t_context, sizeof t_context, "checksum of random body %d", k);
        T_CHECK(fs_ho_checksum(&b) == ref_checksum(&b));
        n_cks++;
    }
    t_context[0] = '\0';
}

/* ---- f: the next slot ---- */

static void test_next_slot(void)
{
    /* every header state (none, each slot), 0 and 1 pending */
    for (int st = -1; st < FS_HO_SLOTS; st++) {
        ho_reset(&ho);
        if (st >= 0) atomic_store(&ho.header, (UINT64_C(41) << 2) | (uint64_t)st);
        snprintf(t_context, sizeof t_context, "f: header names %s%d", st < 0 ? "no slot " : "slot ", st);
        int base = st < 0 ? 0 : st;
        int n0 = fs_ho_next_slot(&ho, 0), n1 = fs_ho_next_slot(&ho, 1);
        T_CHECK(slot_ok(n0) && slot_ok(n1));
        T_CHECK(n0 != st && n1 != st);          /* never the named slot */
        T_CHECK(n1 != n0);                      /* never the pending one */
        T_CHECK(n0 == (base + 1) % 3 && n1 == (base + 2) % 3);
        T_CHECK(fs_ho_last_pubno(&ho) == (st < 0 ? 0u : 41u));
        T_CHECK(header(&ho) == (st < 0 ? 0u : (UINT64_C(41) << 2) | (uint64_t)st));   /* read only */
    }
    /* from each header state: in turn through the other two, the named slot untouched during each write;
       then one written and pending (not named) while the next is written: the third slot */
    static struct fs_ho_copy before, after;
    for (int st = -1; st < FS_HO_SLOTS; st++) {
        ho_reset(&ho);
        uint64_t p0 = 0;
        if (st >= 0) {
            p0 = 100;
            struct fs_reflex *R = fs_ho_begin(&ho, &ho_w, st);
            fill(R ? R : &scratch, p0);
            fs_ho_end(&ho, &ho_w, st, p0, (int)p0);
            fs_ho_publish(&ho, st, p0);
        }
        int prev = -1;
        uint64_t p = p0 + 1;
        for (; p <= p0 + 9; p++) {
            uint64_t hw = header(&ho);
            int named = hw ? (int)(hw & 3u) : -1;
            snprintf(t_context, sizeof t_context, "f: from header state %d, publication %" PRIu64 " (named %d)", st, p,
                     named);
            if (named >= 0) fs_ho_slot_get(&ho, named, &before);
            int s = write_pub(&ho, p, (int)p, 0);
            T_CHECK(s != named);
            T_CHECK(s == ((named < 0 ? 0 : named) + 1) % 3);
            T_CHECK(s != prev);                            /* in turn: never the one just published */
            if (named >= 0) {
                fs_ho_slot_get(&ho, named, &after);
                T_CHECK(memcmp(&before, &after, sizeof before) == 0);
            }
            fs_ho_publish(&ho, s, p);
            T_CHECK(header(&ho) == ((p << 2) | (uint64_t)s));
            T_CHECK(fs_ho_last_pubno(&ho) == p);
            prev = s;
        }
        uint64_t hw = header(&ho);
        int named = (int)(hw & 3u);
        snprintf(t_context, sizeof t_context, "f: from header state %d, one pending (named %d)", st, named);
        T_CHECK(slot_ok(named));
        if (!slot_ok(named)) named = 0;
        fs_ho_slot_get(&ho, named, &before);
        int s1 = write_pub(&ho, p, (int)p, 0);
        int s2 = write_pub(&ho, p + 1, (int)p + 1, 1);
        T_CHECK(s1 != named && s2 != named && s1 != s2);
        fs_ho_slot_get(&ho, named, &after);
        T_CHECK(memcmp(&before, &after, sizeof before) == 0);
        if (slot_ok(s1)) fs_ho_slot_get(&ho, s1, &after);
        T_CHECK(slot_ok(s1) && seq_of(&ho, s1) % 2 == 0 && after.body.pubno == p);   /* s1 left complete */
        fs_ho_publish(&ho, s1, p);
        fs_ho_publish(&ho, s2, p + 1);
        T_CHECK(header(&ho) == (((p + 1) << 2) | (uint64_t)s2));
    }
    t_context[0] = '\0';
}

/* ---- g: the header's order, and what fs_ho_end leaves ---- */

static void test_header_order(void)
{
    const struct fs_reflex *R = NULL;
    ho_reset(&ho);
    fs_ho_reader_init(&rd);
    T_CHECK(rd.has == 0 && rd.adopted == 0 && rd.last_reject == -1);
    for (uint64_t p = 1; p <= 4; p++) {
        uint64_t hw = header(&ho);
        snprintf(t_context, sizeof t_context, "g: publication %" PRIu64, p);
        int s = fs_ho_next_slot(&ho, 0);
        T_CHECK(slot_ok(s));
        if (!slot_ok(s)) s = 0;
        uint64_t q0 = seq_of(&ho, s);
        struct fs_reflex *W = fs_ho_begin(&ho, &ho_w, s);
        T_CHECK(W == &ho_w.body.rx);
        T_CHECK(header(&ho) == hw);                       /* begun: the header unchanged */
        T_CHECK(seq_of(&ho, s) % 2 == 1 && seq_of(&ho, s) != q0);
        fill(W ? W : &scratch, p);
        T_CHECK(header(&ho) == hw);
        T_CHECK(poll_at(&rd, (int)p + 10, &R) == FS_HO_NONE);   /* nothing new for the reader */
        fs_ho_end(&ho, &ho_w, s, p, (int)p + 3);
        T_CHECK(header(&ho) == hw);                       /* complete, not named: the header unchanged */
        static struct fs_ho_copy Sg;
        fs_ho_slot_get(&ho, s, &Sg);
        const struct fs_ho_copy *S = &Sg;
        T_CHECK(seq_of(&ho, s) % 2 == 0 && seq_of(&ho, s) > q0);
        T_CHECK(S->body.pubno == p && S->body.magic == FS_HO_MAGIC && S->body.version == FS_HO_VERSION &&
                S->body.size == sizeof(struct fs_reflex) && S->body.release_tick == (int)p + 3);
        T_CHECK(S->check == ref_checksum(&S->body));
        T_CHECK(diff(&S->body.rx, p) == 0);
        T_CHECK(poll_at(&rd, (int)p + 10, &R) == FS_HO_NONE);
        fs_ho_publish(&ho, s, p);
        T_CHECK(header(&ho) == ((p << 2) | (uint64_t)s)); /* named only now */
        T_CHECK(poll_at(&rd, (int)p + 10, &R) == FS_HO_ADOPTED);
        T_CHECK(R != NULL && diff(R, p) == 0);
    }
    T_CHECK(rd.adopted == 4 && rd.at_release == 0);
    t_context[0] = '\0';
}

/* ---- d: the release tick ---- */

static void test_release(void)
{
    const struct fs_reflex *R = NULL;
    ho_reset(&ho);
    fs_ho_reader_init(&rd);
    snprintf(t_context, sizeof t_context, "d: release tick");
    publish(&ho, 1, 1);
    T_CHECK(poll_at(&rd, 1, &R) == FS_HO_ADOPTED);
    T_CHECK(rd.adopted == 1 && rd.at_release == 1);
    const struct fs_reflex *inuse = R;
    if (inuse) memcpy(&tmp, inuse, sizeof tmp);
    publish(&ho, 2, 500);
    struct counts c0 = counts_of(&rd);
    for (int i = 0; i < 2; i++) {
        T_CHECK(poll_at(&rd, 499, &R) == FS_HO_NOT_YET);
        struct counts c1 = counts_of(&rd);
        T_CHECK(same_counts(&c0, &c1));                      /* nothing marked */
        T_CHECK(inuse && memcmp(inuse, &tmp, sizeof tmp) == 0 && rd.has == 1 &&
                &rd.copy[rd.cur].body.rx == inuse);        /* the reflex in use kept */
    }
    T_CHECK(poll_at(&rd, 500, &R) == FS_HO_ADOPTED);
    T_CHECK(R != NULL && diff(R, 2) == 0);
    T_CHECK(rd.adopted == 2 && rd.at_release == 2);
    T_CHECK(poll_at(&rd, 500, &R) == FS_HO_NONE);
    publish(&ho, 3, 500);
    T_CHECK(poll_at(&rd, 501, &R) == FS_HO_ADOPTED);
    T_CHECK(R != NULL && diff(R, 3) == 0);
    T_CHECK(rd.adopted == 3 && rd.at_release == 2);       /* after its release tick: not counted */
    t_context[0] = '\0';
}

/* ---- e: the private copy ---- */

static void test_private(void)
{
    const struct fs_reflex *R = NULL;
    ho_reset(&ho);
    fs_ho_reader_init(&rd);
    snprintf(t_context, sizeof t_context, "e: private copy");
    publish(&ho, 1, 1);
    T_CHECK(poll_at(&rd, 5, &R) == FS_HO_ADOPTED);
    T_CHECK(R != NULL && in_range(R, sizeof *R, &rd, sizeof rd));   /* in the reader's own memory */
    T_CHECK(R != NULL && !overlaps(R, sizeof *R, &ho, sizeof ho));  /* not in the shared object */
    if (!R) return;
    memcpy(&tmp, R, sizeof tmp);
    T_CHECK(diff(R, 1) == 0);
    memset(ho.slot, 0xA5, sizeof ho.slot);                          /* garbage over every shared slot */
    T_CHECK(memcmp(R, &tmp, sizeof tmp) == 0);
    const struct fs_reflex *R2 = NULL;
    T_CHECK(poll_at(&rd, 6, &R2) == FS_HO_NONE);
    T_CHECK(memcmp(R, &tmp, sizeof tmp) == 0 && diff(R, 1) == 0);
    t_context[0] = '\0';
}

/* ---- c: malformed slots ---- */

static uint64_t c_p;                     /* the last publication number written */
static int c_rt;                         /* its release tick */
static const struct fs_reflex *c_inuse;  /* the reflex in use, as fs_ho_poll gave it */
static struct fs_reflex c_saved;         /* its bytes when adopted */
static unsigned c_rejects, c_accepts;

static int c_write(void)
{
    c_p++;
    c_rt = (int)c_p;
    return write_pub(&ho, c_p, c_rt, 0);
}

/* the reasons' names, as the stress run prints its counts */
static const char *const c_reason[FS_HO_R_COUNT] = {
    [FS_HO_R_HEADER] = "header", [FS_HO_R_ODD] = "odd",       [FS_HO_R_TORN] = "torn",
    [FS_HO_R_PUBNO] = "pubno",   [FS_HO_R_CHECKSUM] = "checksum", [FS_HO_R_MAGIC] = "magic",
    [FS_HO_R_SIZE] = "size",     [FS_HO_R_NONFINITE] = "nonfinite", [FS_HO_R_TIME] = "time",
};

/* what fs_ho_poll did with a publication, in words */
static void c_said(char *buf, size_t n, int rc, int reason, const struct fs_reflex *R)
{
    if (rc == FS_HO_ADOPTED)
        snprintf(buf, n, "%s", R ? "adopted" : "adopted with no reflex given");
    else if (rc == FS_HO_REJECTED)
        snprintf(buf, n, "rejected (%s)", reason >= 0 && reason < FS_HO_R_COUNT ? c_reason[reason] : "no reason");
    else if (rc == FS_HO_NOT_YET)
        snprintf(buf, n, "not yet");
    else if (rc == FS_HO_NONE)
        snprintf(buf, n, "nothing new");
    else
        snprintf(buf, n, "status %d", rc);
}

/* fix: recompute the checksum; hw: store this header word instead of fs_ho_publish; expect: the reason,
   or -1 for an adoption */
static void c_finish(const char *what, int s, int fix, uint64_t hw, int expect)
{
    static struct fs_ho_copy Sc;
    struct fs_ho_copy *S = &Sc;
    const struct fs_reflex *R = NULL;
    fs_ho_slot_get(&ho, s, S);
    if (fix) {
        S->check = fs_ho_checksum(&S->body);
        fs_ho_slot_put(&ho, s, S);
    }
    if (hw)
        atomic_store(&ho.header, hw);
    else
        fs_ho_publish(&ho, s, c_p);
    struct counts c0 = counts_of(&rd);
    snprintf(t_context, sizeof t_context, "c: %s (publication %" PRIu64 ", slot %d)", what, c_p, s);
    int k = c_rt + 1, rc = poll_at(&rd, k, &R);
    /* The case's own verdict, on a line of its own when fs_ho_poll judged this case wrongly. T_CHECK's
       "in case:" line names the case of any failed check, and once a defect has moved the reflex in use (or
       gives the loop the shared slot), the checks below that it is kept fail in every later case too; this
       line is printed only by the case whose own verdict is wrong, whatever happened before it, and even
       after T_CHECK has stopped printing (MANIFEST's expected lines for D2, D3, D30 to D32, D35 and D36). */
    if (expect >= 0 ? !(rc == FS_HO_REJECTED && rd.last_reject == expect) : !(rc == FS_HO_ADOPTED && R != NULL)) {
        char got[64];
        c_said(got, sizeof got, rc, rd.last_reject, R);
        if (expect >= 0)
            fprintf(stderr, "c verdict: %s: %s, expected rejected (%s)\n", what, got, c_reason[expect]);
        else
            fprintf(stderr, "c verdict: %s: %s, expected adopted\n", what, got);
    }
    if (expect >= 0) {
        c_rejects++;
        T_CHECK(rc == FS_HO_REJECTED);
        T_CHECK(rd.last_reject == expect);
        /* counted once, under its reason, and nothing else */
        int counted = rd.adopted == c0.adopted;
        for (int i = 0; i < FS_HO_R_COUNT; i++) counted &= rd.rejected[i] == c0.rejected[i] + (uint64_t)(i == expect);
        T_CHECK(counted);
        /* the reflex in use kept, byte for byte */
        T_CHECK(c_inuse != NULL && rd.has == 1 && &rd.copy[rd.cur].body.rx == c_inuse);
        T_CHECK(c_inuse != NULL && memcmp(c_inuse, &c_saved, sizeof c_saved) == 0);
    } else {
        c_accepts++;
        T_CHECK(rc == FS_HO_ADOPTED && R != NULL);
        T_CHECK(R != NULL && memcmp(R, &S->body.rx, sizeof *R) == 0);
        T_CHECK(rd.adopted == c0.adopted + 1 && memcmp(rd.rejected, c0.rejected, sizeof c0.rejected) == 0);
        if (rc == FS_HO_ADOPTED && R) {
            c_inuse = R;
            memcpy(&c_saved, R, sizeof c_saved);
        }
    }
    T_CHECK(poll_at(&rd, k, &R) == FS_HO_NONE);              /* dealt with: marked */
    t_context[0] = '\0';
}

#define CASE(what, expect, fix, ...)                                                              \
    do {                                                                                          \
        int s_ = c_write();                                                                       \
        static struct fs_ho_copy S_;                                                              \
        struct fs_ho_copy *S = &S_;                                                               \
        fs_ho_slot_get(&ho, s_, S);                                                               \
        struct fs_reflex *R = &S->body.rx;                                                        \
        (void)S;                                                                                  \
        (void)R;                                                                                  \
        __VA_ARGS__;                                                                              \
        fs_ho_slot_put(&ho, s_, S);                                                               \
        c_finish(what, s_, fix, 0, expect);                                                       \
    } while (0)

#define FIX 1
#define KEEP 0
#define ADOPT (-1)

static void test_malformed(void)
{
    ho_reset(&ho);
    fs_ho_reader_init(&rd);
    c_p = 0;
    c_inuse = NULL;
    CASE("a good publication", ADOPT, KEEP, (void)0);
    CASE("a second good publication", ADOPT, KEEP, (void)0);

    /* the sequence word */
    CASE("named slot's sequence word odd, checksum right", FS_HO_R_ODD, FIX, atomic_fetch_add(&ho.slot[s_].seq, 1u));
    /* the checksum */
    CASE("checksum one bit off", FS_HO_R_CHECKSUM, KEEP, S->check ^= 1u);
    CASE("a byte of a row the loop does not read changed, checksum not recomputed", FS_HO_R_CHECKSUM, KEEP,
         R->thr_o[FS_RX_MAXN - 1][FS_ZE - 1] += 1.0);
    CASE("release tick changed, checksum not recomputed", FS_HO_R_CHECKSUM, KEEP, S->body.release_tick += 1);
    /* magic and version */
    CASE("magic number wrong", FS_HO_R_MAGIC, FIX, S->body.magic ^= 0x100u);
    CASE("version wrong", FS_HO_R_MAGIC, FIX, S->body.version += 1u);
    /* sizes */
    CASE("payload size 8 short", FS_HO_R_SIZE, FIX, S->body.size -= 8u);
    CASE("payload size 8 over", FS_HO_R_SIZE, FIX, S->body.size += 8u);
    CASE("n = 0", FS_HO_R_SIZE, FIX, R->n = 0);
    CASE("n = FS_RX_MAXN + 1", FS_HO_R_SIZE, FIX, R->n = FS_RX_MAXN + 1);
    CASE("n = -1", FS_HO_R_SIZE, FIX, R->n = -1);
    CASE("n = INT_MAX", FS_HO_R_SIZE, FIX, R->n = INT_MAX);
    CASE("has_o = 2", FS_HO_R_SIZE, FIX, R->has_o = 2);
    CASE("has_ov = -1", FS_HO_R_SIZE, FIX, R->has_ov = -1);
    CASE("has_known = 2", FS_HO_R_SIZE, FIX, R->has_known = 2);
    CASE("has_model = 2", FS_HO_R_SIZE, FIX, R->has_model = 2);
    CASE("n_futures = -1", FS_HO_R_SIZE, FIX, R->n_futures = -1);
    CASE("n_samples = INT_MIN", FS_HO_R_SIZE, FIX, R->n_samples = INT_MIN);
    /* a number the loop reads not finite */
    CASE("t_obs NaN", FS_HO_R_NONFINITE, FIX, R->t_obs = NAN);
    CASE("t_obs +inf", FS_HO_R_NONFINITE, FIX, R->t_obs = INFINITY);
    CASE("t_obs -inf", FS_HO_R_NONFINITE, FIX, R->t_obs = -INFINITY);
    CASE("kappa NaN", FS_HO_R_NONFINITE, FIX, R->kappa = NAN);
    CASE("mu +inf", FS_HO_R_NONFINITE, FIX, R->mu = INFINITY);
    CASE("s_plan[n - 1] NaN", FS_HO_R_NONFINITE, FIX, R->n = 50; R->s_plan[49] = NAN);
    CASE("psi_plan[0] +inf", FS_HO_R_NONFINITE, FIX, R->n = 50; R->psi_plan[0] = INFINITY);
    CASE("v_plan[n - 1] -inf", FS_HO_R_NONFINITE, FIX, R->n = 50; R->v_plan[49] = -INFINITY);
    CASE("epsi_plan[25] NaN", FS_HO_R_NONFINITE, FIX, R->n = 50; R->epsi_plan[25] = NAN);
    CASE("thr_s[n - 1][71] NaN", FS_HO_R_NONFINITE, FIX, R->n = 50; R->thr_s[49][FS_ZE - 1] = NAN);
    CASE("thr_s[0][0] +inf", FS_HO_R_NONFINITE, FIX, R->n = 50; R->thr_s[0][0] = INFINITY);
    CASE("thr_s[119][36] NaN with n = 120", FS_HO_R_NONFINITE, FIX, R->n = FS_RX_MAXN; R->thr_s[119][36] = NAN);
    CASE("thr_o[n - 1][3] NaN with has_o", FS_HO_R_NONFINITE, FIX, R->n = 50; R->has_o = 1; R->thr_o[49][3] = NAN);
    CASE("known[n - 1][1] +inf with has_known", FS_HO_R_NONFINITE, FIX, R->n = 50; R->has_known = 1;
         R->known[49][1] = INFINITY);
    CASE("known[0][0] NaN with has_known", FS_HO_R_NONFINITE, FIX, R->has_known = 1; R->known[0][0] = NAN);
    CASE("ov NaN with has_ov", FS_HO_R_NONFINITE, FIX, R->has_ov = 1; R->ov = NAN);
    CASE("W[73][1] NaN with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->W[FS_RX_NW - 1][1] = NAN);
    CASE("W[0][0] +inf with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->W[0][0] = INFINITY);
    CASE("mu_z[8] NaN with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->mu_z[8] = NAN);
    CASE("sd[0] +inf with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->sd[0] = INFINITY);
    CASE("lo[4] NaN with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->lo[4] = NAN);
    CASE("hi[8] -inf with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->hi[8] = -INFINITY);
    CASE("ylo[1] NaN with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->ylo[1] = NAN);
    CASE("yhi[0] +inf with has_model", FS_HO_R_NONFINITE, FIX, R->has_model = 1; R->yhi[0] = INFINITY);
    /* the observation time */
    CASE("t_obs at the release tick's time", FS_HO_R_TIME, FIX, R->t_obs = fs_tick_time(S->body.release_tick));
    CASE("t_obs after the release tick's time", FS_HO_R_TIME, FIX,
         R->t_obs = fs_tick_time(S->body.release_tick) + FS_DT);
    CASE("t_obs that of the reflex in use", FS_HO_R_TIME, FIX, R->t_obs = c_saved.t_obs);
    CASE("t_obs before that of the reflex in use", FS_HO_R_TIME, FIX, R->t_obs = c_saved.t_obs - FS_DT);
    /* the publication number */
    CASE("slot's publication number one more than the header's", FS_HO_R_PUBNO, FIX, S->body.pubno += 1);
    CASE("slot's publication number one less than the header's", FS_HO_R_PUBNO, FIX, S->body.pubno -= 1);
    /* the header names no slot */
    {
        int s = c_write();
        c_finish("header's slot index 3", s, FIX, (c_p << 2) | 3u, FS_HO_R_HEADER);
    }

    /* what the loop does not read is not checked for finiteness; the bounds themselves are allowed */
    CASE("rows from n not finite", ADOPT, FIX, R->n = 50; R->s_plan[50] = NAN; R->psi_plan[119] = INFINITY;
         R->v_plan[50] = NAN; R->epsi_plan[50] = NAN; R->thr_s[50][0] = NAN; R->thr_s[119][71] = INFINITY;
         R->has_o = 1; R->thr_o[50][0] = NAN; R->has_known = 1; R->known[50][0] = NAN);
    CASE("thr_o not finite without has_o", ADOPT, FIX, R->has_o = 0; R->thr_o[0][0] = NAN);
    CASE("known not finite without has_known", ADOPT, FIX, R->has_known = 0; R->known[0][0] = INFINITY);
    CASE("ov not finite without has_ov", ADOPT, FIX, R->has_ov = 0; R->ov = NAN);
    CASE("the fit not finite without has_model", ADOPT, FIX, R->has_model = 0; R->W[0][0] = NAN;
         R->mu_z[0] = NAN; R->sd[0] = INFINITY; R->lo[0] = NAN; R->hi[0] = NAN; R->ylo[0] = NAN; R->yhi[1] = NAN);
    CASE("n = 1, every flag 0, counts 0", ADOPT, FIX, R->n = 1; R->has_o = 0; R->has_ov = 0; R->has_known = 0;
         R->has_model = 0; R->n_futures = 0; R->n_samples = 0);
    CASE("n = FS_RX_MAXN, every flag 1", ADOPT, FIX, R->n = FS_RX_MAXN; R->has_o = 1; R->has_ov = 1;
         R->has_known = 1; R->has_model = 1);
    CASE("a last good publication", ADOPT, KEEP, (void)0);
    T_CHECK(rd.adopted == c_accepts && rd.last_reject == FS_HO_R_HEADER);
    uint64_t total = 0;
    for (int i = 0; i < FS_HO_R_COUNT; i++) total += rd.rejected[i];
    T_CHECK(total == c_rejects);
}

/* ---- b: a writer stopped in the middle of a write ---- */

static void test_stopped(int at_end)
{
    const uint64_t K = 10;
    const struct fs_reflex *R = NULL;
    ho_reset(&ho);
    fs_ho_reader_init(&rd);
    for (uint64_t p = 1; p <= K; p++) {
        publish(&ho, p, (int)p);
        snprintf(t_context, sizeof t_context, "b: publication %" PRIu64, p);
        T_CHECK(poll_at(&rd, (int)p, &R) == FS_HO_ADOPTED && R && diff(R, p) == 0);
    }
    const struct fs_reflex *inuse = R;
    if (inuse) memcpy(&tmp, inuse, sizeof tmp);
    uint64_t hw = header(&ho);
    int named = (int)(hw & 3u);
    snprintf(t_context, sizeof t_context, "b: the writer stopped %s", at_end ? "after fs_ho_end" : "half way");
    T_CHECK(hw == ((K << 2) | (uint64_t)named));
    /* the writer: begins K + 1, writes half of it (or all and ends it), and stops */
    int s = fs_ho_next_slot(&ho, 0);
    T_CHECK(slot_ok(s) && s != named);
    if (!slot_ok(s)) s = 0;
    struct fs_reflex *W = fs_ho_begin(&ho, &ho_w, s);
    static struct fs_reflex full;
    fill(&full, K + 1);
    if (at_end) {
        memcpy(W ? W : &scratch, &full, sizeof full);
        fs_ho_end(&ho, &ho_w, s, K + 1, (int)K + 1);
        T_CHECK(seq_of(&ho, s) % 2 == 0);
    } else {
        memcpy(W ? W : &scratch, &full, sizeof full);
        /* stopped in the middle of fs_ho_end's copy into the slot: the first half of its words are the new
           publication's (as fs_ho_end makes them), the rest the older publication's */
        static struct fs_ho_body nb;
        static struct fs_ho_copy half;
        memset(&nb, 0, sizeof nb);
        nb.pubno = K + 1;
        nb.magic = FS_HO_MAGIC;
        nb.version = FS_HO_VERSION;
        nb.size = (uint32_t)sizeof(struct fs_reflex);
        nb.release_tick = (int32_t)K + 1;
        nb.rx = full;
        fs_words_store(ho.slot[s].body, &nb, 8 * (FS_WORDS(struct fs_ho_body) / 2));
        fs_ho_slot_get(&ho, s, &half);
        T_CHECK(half.body.pubno == K + 1 && memcmp(&half.body, &nb, sizeof nb) != 0);   /* half of it */
        T_CHECK(seq_of(&ho, s) % 2 == 1);                  /* the half-written slot odd */
    }
    T_CHECK(header(&ho) == hw);                            /* still the previous publication, the same word */
    struct counts c0 = counts_of(&rd);
    int none = 0;
    for (int k = (int)K + 1; k < (int)K + 50; k++) none += poll_at(&rd, k, &R) == FS_HO_NONE;
    T_CHECK(none == 49);
    struct counts c1 = counts_of(&rd);
    T_CHECK(same_counts(&c0, &c1));                        /* nothing adopted, nothing rejected */
    T_CHECK(inuse && memcmp(inuse, &tmp, sizeof tmp) == 0);
    /* a reader started now adopts the previous publication, not the stopped one */
    fs_ho_reader_init(&rd2);
    T_CHECK(fs_ho_poll(&rd2, &ho, (int)K + 50, fs_tick_time((int)K + 50), &R) == FS_HO_ADOPTED && R &&
            diff(R, K) == 0);
    T_CHECK(fs_ho_poll(&rd2, &ho, (int)K + 51, fs_tick_time((int)K + 51), &R) == FS_HO_NONE);
    /* the restarted writer: its state from the shared object alone */
    uint64_t last = fs_ho_last_pubno(&ho);
    T_CHECK(last == K);
    int s2 = fs_ho_next_slot(&ho, 0);
    T_CHECK(s2 == s);                                      /* the slot the stopped writer left */
    if (!slot_ok(s2)) s2 = 0;
    W = fs_ho_begin(&ho, &ho_w, s2);
    T_CHECK(seq_of(&ho, s2) % 2 == 1);                     /* odd while written, whatever it was */
    fill(W ? W : &scratch, last + 1);
    fs_ho_end(&ho, &ho_w, s2, last + 1, (int)(last + 1) + 60);
    T_CHECK(seq_of(&ho, s2) % 2 == 0);
    T_CHECK(header(&ho) == hw);
    fs_ho_publish(&ho, s2, last + 1);
    T_CHECK(header(&ho) == (((last + 1) << 2) | (uint64_t)s2));
    T_CHECK(poll_at(&rd, (int)K + 70, &R) == FS_HO_ADOPTED && R && diff(R, K + 1) == 0);
    T_CHECK(fs_ho_poll(&rd2, &ho, (int)K + 70, fs_tick_time((int)K + 70), &R) == FS_HO_ADOPTED && R &&
            diff(R, K + 1) == 0);
    T_CHECK(rd.adopted == K + 1 && memcmp(rd.rejected, c0.rejected, sizeof c0.rejected) == 0);
    t_context[0] = '\0';
}

/* ---- a: the stress run ---- */

static _Alignas(64) struct fs_ho sho;  /* the stress run's shared object, in ordinary memory */
static struct fs_ho_writer shw;        /* its writer's own memory */
static struct fs_ho_reader srd;

struct stress {
    uint64_t n;
    _Atomic int done, stop_noise;
    int pin;                           /* the threads are pinned: writer to cpu_w, reader and spinner to cpu_r */
    size_t cpu_w, cpu_r;
    /* the writer's findings */
    uint64_t w_bad_slot, w_named, w_touched, w_ptr, w_header_early, w_header_after;
    /* the reader's */
    uint64_t r_polls, r_adopted, r_torn, r_backwards, r_meta, r_last, r_notyet, r_none, r_rejected, r_after_done;
    uint64_t r_first_torn;
    long r_first_torn_bad;
};

static int pin_self(size_t cpu)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof set, &set);
}

static void *writer(void *arg)
{
    struct stress *st = arg;
    struct fs_ho *h = &sho;
    if (st->pin) pin_self(st->cpu_w);
    for (uint64_t p = 1; p <= st->n; p++) {
        uint64_t hw = atomic_load_explicit(&h->header, memory_order_relaxed);
        int named = hw ? (int)(hw & 3u) : -1;
        int s = fs_ho_next_slot(h, 0);
        if (!slot_ok(s)) {
            st->w_bad_slot++;
            s = 0;
        }
        if (s == named) st->w_named++;
        uint64_t nseq = 0, nchk = 0;
        if (slot_ok(named)) {
            nseq = atomic_load_explicit(&h->slot[named].seq, memory_order_relaxed);
            nchk = h->slot[named].check;
        }
        struct fs_reflex *R = fs_ho_begin(h, &shw, s);
        if (R != &shw.body.rx) st->w_ptr++;
        if (atomic_load_explicit(&h->header, memory_order_relaxed) != hw) st->w_header_early++;
        fill(R ? R : &scratch, p);
        fs_ho_end(h, &shw, s, p, (int)p);
        if (atomic_load_explicit(&h->header, memory_order_relaxed) != hw) st->w_header_early++;
        if (slot_ok(named) &&
            (atomic_load_explicit(&h->slot[named].seq, memory_order_relaxed) != nseq || h->slot[named].check != nchk))
            st->w_touched++;
        fs_ho_publish(h, s, p);
        if (atomic_load_explicit(&h->header, memory_order_relaxed) != ((p << 2) | (uint64_t)s)) st->w_header_after++;
    }
    atomic_store_explicit(&st->done, 1, memory_order_release);
    return NULL;
}

static void *reader(void *arg)
{
    struct stress *st = arg;
    if (st->pin) pin_self(st->cpu_r);
    fs_ho_reader_init(&srd);
    uint64_t last = 0;
    for (;;) {
        int done = atomic_load_explicit(&st->done, memory_order_acquire);
        const struct fs_reflex *R = NULL;
        int rc = fs_ho_poll(&srd, &sho, INT_MAX, 1e9, &R);
        st->r_polls++;
        if (rc == FS_HO_ADOPTED) {
            st->r_adopted++;
            if (!R) {
                st->r_torn++;
                continue;
            }
            /* the publication the copy says it is, from its first double (p * 2^15) */
            uint64_t p = (R->kappa >= 0 && R->kappa < 0x1p52) ? (uint64_t)R->kappa >> 15 : 0;
            long bad = diff(R, p);
            if (bad != 0 || p == 0) {
                if (st->r_torn++ == 0) {
                    st->r_first_torn = p;
                    st->r_first_torn_bad = bad;
                }
            }
            const struct fs_ho_body *b = (const struct fs_ho_body *)(const void *)((const char *)R -
                                                                                   offsetof(struct fs_ho_body, rx));
            if (b->pubno != p || b->release_tick != (int)p) st->r_meta++;
            if (p <= last) st->r_backwards++;
            last = p;
        } else if (rc == FS_HO_NOT_YET) {
            st->r_notyet++;
        } else if (rc == FS_HO_REJECTED) {
            st->r_rejected++;
        } else {
            st->r_none++;
        }
        if (done) {
            /* the writer is done: a poll that finds nothing new has dealt with its last publication */
            if (rc == FS_HO_NONE || ++st->r_after_done > 1000) break;
        }
    }
    st->r_last = last;
    return NULL;
}

static void *spinner(void *arg)
{
    struct stress *st = arg;
    volatile uint64_t x = 0;
    if (st->pin) pin_self(st->cpu_r);
    while (!atomic_load_explicit(&st->stop_noise, memory_order_relaxed)) x = x + 1;
    return NULL;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

static void test_stress(uint64_t n)
{
    static struct stress st;
    pthread_t tw, tr, tn;
    memset(&st, 0, sizeof st);
    ho_reset(&sho);
    st.n = n;
    /* two processors this process may run on, the writer on one, the reader and the spinner on the other:
       of five or more, the third and the fifth (different cores whether a core's two threads are numbered
       next to each other or half the count apart, and not the first two);
       else the first and the last */
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof set, &set) == 0 && CPU_COUNT(&set) >= 2) {
        int cnt = CPU_COUNT(&set), want_w = cnt >= 5 ? 2 : 0, want_r = cnt >= 5 ? 4 : cnt - 1, idx = 0;
        for (size_t c = 0; c < CPU_SETSIZE; c++)
            if (CPU_ISSET(c, &set)) {
                if (idx == want_w) st.cpu_w = c;
                if (idx == want_r) st.cpu_r = c;
                idx++;
            }
        st.pin = 1;
    }
    double t0 = now_s();
    if (st.pin) T_CHECK(pthread_create(&tn, NULL, spinner, &st) == 0);
    T_CHECK(pthread_create(&tr, NULL, reader, &st) == 0);
    T_CHECK(pthread_create(&tw, NULL, writer, &st) == 0);
    pthread_join(tw, NULL);
    pthread_join(tr, NULL);
    atomic_store(&st.stop_noise, 1);
    if (st.pin) pthread_join(tn, NULL);
    double dt = now_s() - t0;
    uint64_t *rj = srd.rejected;
    char how[96];
    if (st.pin)
        snprintf(how, sizeof how, "writer on processor %zu, reader with a spinner on %zu", st.cpu_w, st.cpu_r);
    else
        snprintf(how, sizeof how, "not pinned");
    printf("H11 stress: %" PRIu64 " publications in %.1f s (%s); reader: %" PRIu64 " polls, %" PRIu64
           " adopted (the last %" PRIu64 "), %" PRIu64 " not yet, rejected %" PRIu64 ": header %" PRIu64 ", odd %" PRIu64
           ", torn %" PRIu64 ", pubno %" PRIu64 ", checksum %" PRIu64 ", magic %" PRIu64 ", size %" PRIu64
           ", nonfinite %" PRIu64 ", time %" PRIu64 "; torn adoptions %" PRIu64 "\n",
           n, dt, how, st.r_polls, st.r_adopted, st.r_last,
           st.r_notyet, st.r_rejected, rj[FS_HO_R_HEADER], rj[FS_HO_R_ODD], rj[FS_HO_R_TORN], rj[FS_HO_R_PUBNO],
           rj[FS_HO_R_CHECKSUM], rj[FS_HO_R_MAGIC], rj[FS_HO_R_SIZE], rj[FS_HO_R_NONFINITE], rj[FS_HO_R_TIME],
           st.r_torn);
    if (st.r_torn)
        fprintf(stderr, "first torn adoption: says publication %" PRIu64 ", %ld fields differ from it\n",
                st.r_first_torn, st.r_first_torn_bad);
    snprintf(t_context, sizeof t_context, "a: stress, %" PRIu64 " publications", n);
    T_CHECK(st.r_torn == 0);                               /* no torn adoption */
    T_CHECK(st.r_meta == 0);                               /* each adopted copy's pubno and release tick its own */
    T_CHECK(st.r_backwards == 0);                          /* adopted numbers increase */
    T_CHECK(st.r_adopted > 0 && st.r_adopted == srd.adopted);
    T_CHECK(st.r_last == n);                               /* the last publication adopted */
    T_CHECK(rj[FS_HO_R_ODD] + rj[FS_HO_R_TORN] >= 1);      /* the concurrency was exercised */
    /* the writer's data never fail these; a torn copy past the sequence check would fail the checksum */
    T_CHECK(rj[FS_HO_R_HEADER] == 0 && rj[FS_HO_R_CHECKSUM] == 0 && rj[FS_HO_R_MAGIC] == 0 && rj[FS_HO_R_SIZE] == 0 &&
            rj[FS_HO_R_NONFINITE] == 0 && rj[FS_HO_R_TIME] == 0);
    T_CHECK(st.r_notyet == 0 && srd.at_release == 0);
    T_CHECK(st.r_after_done <= 1000);
    /* the writer's side: never the named slot, the named slot untouched, the header only in fs_ho_publish */
    T_CHECK(st.w_bad_slot == 0);
    T_CHECK(st.w_named == 0);
    T_CHECK(st.w_touched == 0);
    T_CHECK(st.w_ptr == 0);
    T_CHECK(st.w_header_early == 0);
    T_CHECK(st.w_header_after == 0);
    if (st.w_named || st.w_touched || st.w_ptr || st.w_header_early || st.w_header_after || st.w_bad_slot)
        fprintf(stderr, "writer: next slot out of range %" PRIu64 ", named slot begun %" PRIu64
                ", named slot changed %" PRIu64 ", payload elsewhere %" PRIu64 ", header changed before publish %" PRIu64
                ", header not the publication after it %" PRIu64 "\n",
                st.w_bad_slot, st.w_named, st.w_touched, st.w_ptr, st.w_header_early, st.w_header_after);
    t_context[0] = '\0';
}

int main(int argc, char **argv)
{
    uint64_t n = DEFAULT_N;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            char *end;
            unsigned long long v = strtoull(argv[++i], &end, 10);
            if (*end != '\0' || v < 1 || v > 1000000000ull) {
                fprintf(stderr, "test_handover: -n takes 1 to 1000000000\n");
                return 2;
            }
            n = v;
        } else {
            fprintf(stderr, "usage: test_handover [-n N]\n");
            return 2;
        }
    }
    /* each part's failed and total checks, for the summary */
    char parts[512] = "";
    size_t len = 0;
    unsigned long c0, f0;
#define PART(name, call)                                                                                    \
    do {                                                                                                    \
        c0 = t_checks;                                                                                      \
        f0 = t_failures;                                                                                    \
        call;                                                                                               \
        if (len < sizeof parts)                                                                             \
            len += (size_t)snprintf(parts + len, sizeof parts - len, "%s%s %lu/%lu", len ? ", " : "", name, \
                                    t_failures - f0, t_checks - c0);                                        \
    } while (0)
    PART("checksum", test_checksum());
    PART("f next slot", test_next_slot());
    PART("g header order", test_header_order());
    PART("d release tick", test_release());
    PART("e private copy", test_private());
    PART("c malformed", test_malformed());
    PART("b stopped mid-write", test_stopped(0));
    PART("b stopped before publish", test_stopped(1));
    PART("a stress", test_stress(n));
#undef PART
    printf("H11: checksum %lu cases; malformed %u rejected and %u adopted cases; failed/checks by part: %s\n", n_cks,
           c_rejects, c_accepts, parts);
    return t_report("test_handover (H11)");
}
