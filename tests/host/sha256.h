/*
 * SHA-256 (FIPS 180-4), for the host tests only: they compare long streams with digests that
 * tools/record_inputs.py computes with Python's hashlib.
 */
#ifndef FS_SHA256_H
#define FS_SHA256_H

#include <stddef.h>
#include <stdint.h>

struct fs_sha256 {
    uint32_t h[8];
    uint64_t len;          /* bytes so far */
    unsigned char buf[64];
    size_t nbuf;
};

void fs_sha256_init(struct fs_sha256 *s);
void fs_sha256_update(struct fs_sha256 *s, const void *data, size_t n);
/* Writes the digest as 64 lowercase hexadecimal digits and a terminating NUL. */
void fs_sha256_hex(struct fs_sha256 *s, char out[65]);

#endif
