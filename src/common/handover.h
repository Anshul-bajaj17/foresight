/*
 * The reflex handover (PLAN.md 3): foresight's AI (the writer) hands each reflex to its loop (the reader)
 * through three slots and a header in the AI's shared object, so that the loop can never use a
 * half-written reflex (PLAN.md 3.3):
 *
 *   - each slot carries a sequence word (odd while the slot is written, even when it is complete), the
 *     publication number, the release tick, a magic number, a version, the payload's size and a checksum
 *     of all of these but the sequence word, and of the payload (FNV-1a over 64-bit words in four lanes, each lane finished with a
 *     mixer, the lanes then combined);
 *   - the writer fills the payload in its own memory (struct fs_ho_writer) and writes it into a slot the
 *     header does not name, in turn through the other two (fs_ho_next_slot), and names it in the header only
 *     when it is complete: a release fence, then one atomic store of the header's single 64-bit word
 *     (publication number << 2 | slot);
 *   - a slot's checksum and body are 64-bit atomic words, written and read only with relaxed atomic stores and
 *     loads (seqword.h, PLAN.md decision 68), so that a copy overlapping a write is no data race in C11;
 *   - the reader reads the header with acquire ordering, checks that the named slot's sequence word is
 *     even, copies the slot word by word into its own private memory, and checks on the copy: the sequence word
 *     unchanged across the copy, the publication number the header's, the checksum, the magic number and
 *     version, every size within its bound, every number it will read finite, the observation time
 *     before the release tick and later than that of the reflex in use. Only then does it switch its
 *     private pointer. A failed check discards the copy and keeps the reflex in use; it is counted.
 *
 * Nothing here allocates or makes a system call: the loop calls fs_ho_poll inside its tick.
 */
#ifndef FS_HANDOVER_H
#define FS_HANDOVER_H

#include <stdatomic.h>
#include <stdint.h>

#include "reflex.h"
#include "seqword.h"

#define FS_HO_SLOTS 3
#define FS_HO_MAGIC 0x46535258u        /* "FSRX" */
#define FS_HO_VERSION 1u

/* One slot's body, as plain memory (the writer's, the reader's copies). The checksum covers every byte of it, as
   64-bit words. */
struct fs_ho_body {
    uint64_t pubno;                    /* the publication number, from 1 */
    uint32_t magic, version;
    uint32_t size;                     /* sizeof(struct fs_reflex) */
    int32_t release_tick;              /* the tick from which the loop may use it */
    struct fs_reflex rx;
};

/* One slot in the shared object: the body as words (seqword.h) */
struct fs_ho_slot {
    _Atomic uint64_t seq;              /* odd while written, even when complete */
    _Atomic uint64_t check;            /* fs_ho_checksum() of the body */
    _Atomic uint64_t body[FS_WORDS(struct fs_ho_body)];
};

/* The writer's part of the AI's shared object. header: 0 before the first publication, else
   (pubno << 2) | slot. */
struct fs_ho {
    _Atomic uint64_t header;
    struct fs_ho_slot slot[FS_HO_SLOTS];
};

/* Why a publication was not adopted (the reader's counters, indexed by these) */
enum fs_ho_reject {
    FS_HO_R_HEADER = 0,                /* the header names no slot (slot index 3) */
    FS_HO_R_ODD,                       /* the named slot's sequence word was odd before the copy */
    FS_HO_R_TORN,                      /* the sequence word changed during the copy */
    FS_HO_R_PUBNO,                     /* the slot holds another publication than the header names */
    FS_HO_R_CHECKSUM,
    FS_HO_R_MAGIC,                     /* magic number or version */
    FS_HO_R_SIZE,                      /* the payload's size, or a size inside it, out of its bound */
    FS_HO_R_NONFINITE,                 /* a number the loop reads is NaN or infinite */
    FS_HO_R_TIME,                      /* observation time not before the release tick, or not later than
                                          that of the reflex in use */
    FS_HO_R_COUNT
};

/* The checksum of a body: FNV-1a over its 64-bit words in four lanes (word i into lane i % 4), each lane
   finished with splitmix64's mixer, the four results combined by FNV-1a. */
uint64_t fs_ho_checksum(const struct fs_ho_body *b);

/* ---- the writer (the AI) ---- */

/* The writer's own memory: the body of the slot it writes (PLAN.md decision 68) */
struct fs_ho_writer {
    struct fs_ho_body body;
};

/* The slot to write the next publication into, with pending publications already written and not yet
   named (0 or 1): never the slot the header names, nor a pending one. (named + 1 + pending) % 3; before
   the first publication the header names no slot and slot (1 + pending) % 3 is used. */
int fs_ho_next_slot(const struct fs_ho *h, int pending);

/* The publication number of the last publication the header names (0 if none): a restarted writer goes
   on from it. */
uint64_t fs_ho_last_pubno(const struct fs_ho *h);

/* Starts writing slot: its sequence word becomes odd (release ordering for what follows). Returns the
   payload to fill, in w. */
struct fs_reflex *fs_ho_begin(struct fs_ho *h, struct fs_ho_writer *w, int slot);

/* Ends writing slot: sets w's pubno, magic, version, size and release_tick, and its checksum; stores the checksum
   and the body into the slot's words (relaxed), then (release) the sequence word even. The slot is complete but not
   named. */
void fs_ho_end(struct fs_ho *h, struct fs_ho_writer *w, int slot, uint64_t pubno, int release_tick);

/* Names slot in the header: a release fence, then one atomic store of (pubno << 2) | slot. Only for a
   slot that fs_ho_end completed with this pubno. */
void fs_ho_publish(struct fs_ho *h, int slot, uint64_t pubno);

/* A slot as private memory: the reader's copies, and the tests' view of a slot */
struct fs_ho_copy {
    uint64_t seq, check;
    struct fs_ho_body body;
};

/* For the tests, and fs_sim's look at a slot between ticks: slot's sequence word, checksum and body into c, and c's
   checksum and body back into the slot (not its sequence word); relaxed atomic loads and stores, nothing checked,
   and no fence */
void fs_ho_slot_get(const struct fs_ho *h, int slot, struct fs_ho_copy *c);
void fs_ho_slot_put(struct fs_ho *h, int slot, const struct fs_ho_copy *c);

/* ---- the reader (the loop) ---- */

struct fs_ho_reader {
    struct fs_ho_copy copy[2];         /* private: the one in use and the one the next copy goes into */
    int cur;                           /* copy[cur] is in use when has */
    int has;                           /* a reflex is in use */
    uint64_t seen;                     /* the last header word dealt with (adopted or rejected) */
    uint64_t adopted, at_release;      /* adoptions; of them, in their release tick */
    uint64_t rejected[FS_HO_R_COUNT];
    int last_reject;                   /* the last rejection's reason, -1 if none */
};

void fs_ho_reader_init(struct fs_ho_reader *r);

enum { FS_HO_NONE = 0, FS_HO_ADOPTED = 1, FS_HO_NOT_YET = 2, FS_HO_REJECTED = -1 };

/* The loop's adoption at tick k (time t = k * DT): if the header names a publication not yet dealt with,
   copy and check it. Returns FS_HO_ADOPTED (and *out = the private copy's reflex, which stays unchanged
   until the next adoption), FS_HO_NOT_YET (the release tick has not come: nothing is marked, the loop
   tries again at its next tick), FS_HO_REJECTED (counted; the reflex in use is kept), or FS_HO_NONE. */
int fs_ho_poll(struct fs_ho_reader *r, const struct fs_ho *h, int k, double t, const struct fs_reflex **out);

#endif
