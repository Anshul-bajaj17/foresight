/* FNV-1a, 64 bits. See digest.h. Copied from Trimaran's src/core/digest.c (bcfe765, MIT). */
#include "digest.h"

uint64_t fs_digest_update(uint64_t h, const void *data, size_t len)
{
    const uint8_t *p = data;

    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= UINT64_C(0x100000001b3);
    }
    return h;
}
