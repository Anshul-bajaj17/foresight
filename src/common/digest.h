/*
 * A 64-bit digest of bytes: FNV-1a. It guards against accidents, not against an adversary. Used to
 * compare runs bit for bit without moving them (E4, PLAN.md 6.2: the applied commands of every tick and
 * the final state).
 * Copied from Trimaran's src/core/digest.h (bcfe765, MIT); fs_digest_update added.
 */
#ifndef FS_DIGEST_H
#define FS_DIGEST_H

#include <stddef.h>
#include <stdint.h>

#define FS_DIGEST_INIT UINT64_C(0xcbf29ce484222325)

/* the digest h continued over len bytes */
uint64_t fs_digest_update(uint64_t h, const void *data, size_t len);

/* the digest of len bytes */
static inline uint64_t fs_digest64(const void *data, size_t len)
{
    return fs_digest_update(FS_DIGEST_INIT, data, len);
}

#endif
