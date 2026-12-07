/*
 * The reflex handover (handover.h, PLAN.md 3). Nothing here allocates or makes a system call, and every
 * loop has a fixed bound (the slot's size, FS_RX_MAXN rows).
 *
 * Memory ordering: the seqlock of Boehm, "Can seqlocks get along with programming language memory models?",
 * 2012, in C11. The slot's data (its checksum and body) are 64-bit atomic words, written and read only with
 * relaxed atomic stores and loads (seqword.h, PLAN.md decision 68); the sequence word and the header are atomics
 * with the orderings below:
 *   - fs_ho_begin: the slot's sequence word made odd (relaxed store), then a release fence. A reader whose copy
 *     loads any word stored after this fence synchronizes with it through its own acquire fence, and so its
 *     second load of the sequence word sees the odd word or a later one;
 *   - fs_ho_end: the payload's metadata and its checksum computed in the writer's own memory, a release fence,
 *     the checksum and the body stored into the slot's words (relaxed), then the word made even with a release
 *     store: a reader that loads that even word with acquire ordering sees every word stored before it. The
 *     fence is fs_ho_end's own because the thread that completes a slot need not be the one that began it (in
 *     real-time mode fs_ho_begin runs on the AI's main thread and fs_ho_end on its fit thread, which the main
 *     thread's hand-over orders after the odd store): a reader whose copy loads any of these words synchronizes
 *     with this fence through its own acquire fence, and so sees the odd word or a later one when it loads the
 *     sequence word again;
 *   - fs_ho_publish: a release fence, then the header's single word stored with release ordering;
 *   - fs_ho_poll: the header and the named slot's word loaded with acquire ordering, the slot's words copied
 *     (relaxed loads), an acquire fence, the word loaded again (relaxed). If the word was even and is unchanged,
 *     no write into the slot overlapped the copy, and the copy is the one publication the even word completed.
 * Every access to the shared slot is atomic, so a copy that overlaps a write is no data race: it reads words of
 * two versions, and the sequence word rejects it. The checksum of the copy is a second guard.
 *
 * The checksum (FNV-1a over the body's 64-bit words in four lanes, word i into lane i % 4, each lane
 * starting from FNV's offset basis and finished with splitmix64's mixer; the four results combined by
 * FNV-1a over them as words) reads every byte of the body, padding included; the reader copies those
 * bytes too, so the writer's and the reader's sums are over the same bytes.
 */
#include "handover.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "fs_sched.h"

_Static_assert(sizeof(struct fs_ho_body) % 8 == 0, "the checksum reads the body as whole 64-bit words");
_Static_assert(FS_HO_SLOTS == 3, "the header's two slot bits name slot 0 to 2; 3 names none");

#define FNV_BASIS UINT64_C(0xcbf29ce484222325)
#define FNV_PRIME UINT64_C(0x100000001b3)

/* splitmix64's finaliser */
static uint64_t mix64(uint64_t z)
{
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}

uint64_t fs_ho_checksum(const struct fs_ho_body *b)
{
    const unsigned char *q = (const unsigned char *)b;
    const size_t nw = sizeof *b / 8;
    uint64_t l[4] = {FNV_BASIS, FNV_BASIS, FNV_BASIS, FNV_BASIS}, w[32];
    size_t i = 0;
    /* the words read 32 at a time through memcpy (the body is not an array of words); a multiple of 4,
       so word i + j goes into lane j % 4. (Fewer, larger copies: as fast without the sanitizers, and
       ASan's memcpy is a call.) */
    for (; i + 32 <= nw; i += 32) {
        memcpy(w, q + 8 * i, sizeof w);
        for (int j = 0; j < 32; j += 4) {
            l[0] = (l[0] ^ w[j]) * FNV_PRIME;
            l[1] = (l[1] ^ w[j + 1]) * FNV_PRIME;
            l[2] = (l[2] ^ w[j + 2]) * FNV_PRIME;
            l[3] = (l[3] ^ w[j + 3]) * FNV_PRIME;
        }
    }
    for (; i < nw; i++) {
        uint64_t x;
        memcpy(&x, q + 8 * i, sizeof x);
        l[i % 4] = (l[i % 4] ^ x) * FNV_PRIME;
    }
    uint64_t h = FNV_BASIS;
    for (int k = 0; k < 4; k++) h = (h ^ mix64(l[k])) * FNV_PRIME;
    return h;
}

/* ---- the writer ---- */

int fs_ho_next_slot(const struct fs_ho *h, int pending)
{
    /* the named slot; 0 before the first publication (the header is 0), and (1 + pending) % 3 is used,
       as it is when a corrupt header names slot 3 */
    int named = (int)(atomic_load_explicit(&h->header, memory_order_acquire) & 3u);
    return (named + 1 + (pending != 0)) % FS_HO_SLOTS;
}

uint64_t fs_ho_last_pubno(const struct fs_ho *h)
{
    return atomic_load_explicit(&h->header, memory_order_acquire) >> 2;
}

struct fs_reflex *fs_ho_begin(struct fs_ho *h, struct fs_ho_writer *w, int slot)
{
    struct fs_ho_slot *s = &h->slot[slot];
    uint64_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
    /* odd: one more if it is even; two more if a writer stopped in the middle of a write left it odd, so
       that it stays odd and still changes */
    atomic_store_explicit(&s->seq, q + 1u + (q & 1u), memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    return &w->body.rx;
}

void fs_ho_end(struct fs_ho *h, struct fs_ho_writer *w, int slot, uint64_t pubno, int release_tick)
{
    struct fs_ho_slot *s = &h->slot[slot];
    struct fs_ho_body *b = &w->body;
    b->pubno = pubno;
    b->magic = FS_HO_MAGIC;
    b->version = FS_HO_VERSION;
    b->size = (uint32_t)sizeof(struct fs_reflex);
    b->release_tick = (int32_t)release_tick;
    const uint64_t check = fs_ho_checksum(b);
    atomic_thread_fence(memory_order_release);    /* the odd word before the words, whichever thread began the slot */
    atomic_store_explicit(&s->check, check, memory_order_relaxed);
    fs_words_store(s->body, b, sizeof *b);
    uint64_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
    atomic_store_explicit(&s->seq, (q | 1u) + 1u, memory_order_release);    /* even, and changed */
}

void fs_ho_publish(struct fs_ho *h, int slot, uint64_t pubno)
{
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&h->header, (pubno << 2) | ((uint64_t)slot & 3u), memory_order_release);
}

void fs_ho_slot_get(const struct fs_ho *h, int slot, struct fs_ho_copy *c)
{
    const struct fs_ho_slot *s = &h->slot[slot];
    c->seq = atomic_load_explicit(&s->seq, memory_order_relaxed);
    c->check = atomic_load_explicit(&s->check, memory_order_relaxed);
    fs_words_load(&c->body, s->body, sizeof c->body);
}

void fs_ho_slot_put(struct fs_ho *h, int slot, const struct fs_ho_copy *c)
{
    struct fs_ho_slot *s = &h->slot[slot];
    atomic_store_explicit(&s->check, c->check, memory_order_relaxed);
    fs_words_store(s->body, &c->body, sizeof c->body);
}

/* ---- the reader ---- */

void fs_ho_reader_init(struct fs_ho_reader *r)
{
    memset(r, 0, sizeof *r);
    r->last_reject = -1;
}

static int reject(struct fs_ho_reader *r, uint64_t hw, int why)
{
    r->seen = hw;
    r->rejected[why]++;
    r->last_reject = why;
    return FS_HO_REJECTED;
}

static int is_flag(int x)
{
    return x == 0 || x == 1;
}

/* every size within its bound */
static int sizes_ok(const struct fs_ho_body *b)
{
    const struct fs_reflex *R = &b->rx;
    return b->size == sizeof(struct fs_reflex) && R->n >= 1 && R->n <= FS_RX_MAXN && is_flag(R->has_o) &&
           is_flag(R->has_ov) && is_flag(R->has_known) && is_flag(R->has_model) && R->n_futures >= 0 &&
           R->n_samples >= 0;
}

static int finite_run(const double *x, int n)
{
    int ok = 1;
    for (int i = 0; i < n; i++) ok &= isfinite(x[i]) != 0;
    return ok;
}

/* every number the loop reads finite (fs_rx_thr, fs_rx_eval, fs_rx_inside, fs_rx_is_known and the tick):
   rows from n on, and the tables a flag switches off, are never read. R's sizes are within their bounds. */
static int finite_ok(const struct fs_reflex *R)
{
    const int n = R->n;
    int ok = isfinite(R->t_obs) && isfinite(R->kappa) && isfinite(R->mu);
    ok = ok && finite_run(R->s_plan, n) && finite_run(R->psi_plan, n) && finite_run(R->v_plan, n) &&
         finite_run(R->epsi_plan, n);
    for (int j = 0; ok && j < n; j++) ok = finite_run(R->thr_s[j], FS_ZE);
    if (R->has_o)
        for (int j = 0; ok && j < n; j++) ok = finite_run(R->thr_o[j], FS_ZE);
    if (R->has_known)
        for (int j = 0; ok && j < n; j++) ok = finite_run(R->known[j], 2);
    if (R->has_ov) ok = ok && isfinite(R->ov);
    if (R->has_model) {
        for (int j = 0; ok && j < FS_RX_NW; j++) ok = finite_run(R->W[j], 2);
        ok = ok && finite_run(R->mu_z, FS_NF) && finite_run(R->sd, FS_NF) && finite_run(R->lo, FS_NF) &&
             finite_run(R->hi, FS_NF) && finite_run(R->ylo, 2) && finite_run(R->yhi, 2);
    }
    return ok;
}

int fs_ho_poll(struct fs_ho_reader *r, const struct fs_ho *h, int k, double t, const struct fs_reflex **out)
{
    (void)t;                           /* the release tick's time is computed from the slot's release tick */
    const uint64_t hw = atomic_load_explicit(&h->header, memory_order_acquire);
    if (hw == 0 || hw == r->seen) return FS_HO_NONE;
    const unsigned idx = (unsigned)(hw & 3u);
    if (idx >= FS_HO_SLOTS) return reject(r, hw, FS_HO_R_HEADER);
    const struct fs_ho_slot *s = &h->slot[idx];
    const uint64_t q0 = atomic_load_explicit(&s->seq, memory_order_acquire);
    if (q0 & 1u) return reject(r, hw, FS_HO_R_ODD);

    /* the copy goes into the private copy not in use */
    const int next = r->cur == 0 ? 1 : 0;
    struct fs_ho_copy *c = &r->copy[next];
    c->check = atomic_load_explicit(&s->check, memory_order_relaxed);
    fs_words_load(&c->body, s->body, sizeof c->body);
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&s->seq, memory_order_relaxed) != q0) return reject(r, hw, FS_HO_R_TORN);
    c->seq = q0;

    /* the checks, on the copy only */
    const struct fs_ho_body *b = &c->body;
    if (b->pubno != hw >> 2) return reject(r, hw, FS_HO_R_PUBNO);
    if (fs_ho_checksum(b) != c->check) return reject(r, hw, FS_HO_R_CHECKSUM);
    if (b->magic != FS_HO_MAGIC || b->version != FS_HO_VERSION) return reject(r, hw, FS_HO_R_MAGIC);
    if (!sizes_ok(b)) return reject(r, hw, FS_HO_R_SIZE);
    if (!finite_ok(&b->rx)) return reject(r, hw, FS_HO_R_NONFINITE);
    if (!(b->rx.t_obs < fs_tick_time(b->release_tick)) || (r->has && !(b->rx.t_obs > r->copy[r->cur].body.rx.t_obs)))
        return reject(r, hw, FS_HO_R_TIME);
    /* not yet released: nothing is marked, and the loop tries again at its next tick */
    if (k < b->release_tick) return FS_HO_NOT_YET;

    r->cur = next;
    r->has = 1;
    r->seen = hw;
    r->adopted++;
    if (k == b->release_tick) r->at_release++;
    if (out) *out = &c->body.rx;
    return FS_HO_ADOPTED;
}
