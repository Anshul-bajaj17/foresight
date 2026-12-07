/*
 * The data of a record behind a sequence word (PLAN.md decision 68). Every shared record that a reader may copy
 * while its writer writes it (the reflex's slots, handover.h; the frames, the observations, the loop's command and
 * held-command ring and the AI's publication, shm.h; the truth ring, truth.h) keeps its data as _Atomic uint64_t
 * words, written and read only with relaxed atomic stores and loads. Each record's sequence word and fences are its
 * own, as before; with every access to the data atomic, they order them as C11 defines it (the seqlock of Boehm,
 * "Can seqlocks get along with programming language memory models?", 2012), and a copy that overlaps a write is no
 * data race: it only reads words of two versions, which the sequence word then rejects.
 *
 * A word carries 8 bytes of the record's plain structure, copied bit for bit (doubles included): the numbers read
 * are exactly those written.
 */
#ifndef FS_SEQWORD_H
#define FS_SEQWORD_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The objects are mapped by several processes: their 64-bit atomics must be lock-free (C11 7.17.5: lock-free
   operations are meant to be address-free, so that processes can communicate through memory they share).
   uint64_t is unsigned long or unsigned long long; both must be. */
_Static_assert(ATOMIC_LONG_LOCK_FREE == 2 && ATOMIC_LLONG_LOCK_FREE == 2, "64-bit atomics are lock-free");
_Static_assert(sizeof(uint64_t) == 8 && sizeof(_Atomic uint64_t) == 8, "a word is 8 bytes");

/* the words of a record type; a type whose size is not a multiple of 8 does not compile (a negative array size) */
#define FS_WORDS(T) (sizeof(T) / 8 + 0 * sizeof(char[sizeof(T) % 8 == 0 ? 1 : -1]))

/* size bytes of src (a multiple of 8) into the words w: relaxed atomic stores */
static inline void fs_words_store(_Atomic uint64_t *w, const void *src, size_t size)
{
    const unsigned char *p = src;
    for (size_t i = 0; i < size / 8; i++) {
        uint64_t x;
        memcpy(&x, p + 8 * i, sizeof x);
        atomic_store_explicit(&w[i], x, memory_order_relaxed);
    }
}

/* size bytes (a multiple of 8) from the words w into dst: relaxed atomic loads */
static inline void fs_words_load(void *dst, const _Atomic uint64_t *w, size_t size)
{
    unsigned char *p = dst;
    for (size_t i = 0; i < size / 8; i++) {
        uint64_t x = atomic_load_explicit(&w[i], memory_order_relaxed);
        memcpy(p + 8 * i, &x, sizeof x);
    }
}

#endif
