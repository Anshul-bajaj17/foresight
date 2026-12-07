/*
 * NumPy's random generator, ported bit-exactly (PLAN.md 1.5): default_rng(seed) is PCG64 seeded through
 * SeedSequence(seed), and normal draws use NumPy's ziggurat with NumPy's tables. Sources and licences:
 * src/rng/numpy/SOURCE.md. The world's sensor noise and the AI's imagined sensor noise come from it.
 *
 * Seeds are non-negative integers below 2^64 (the reference's are seed * 7919 + 13 and
 * int(t_obs * 1000) + 7).
 */
#ifndef FS_RNG_H
#define FS_RNG_H

#include <stdint.h>

__extension__ typedef unsigned __int128 fs_u128;

struct fs_rng {
    fs_u128 state, inc;
};

/* SeedSequence(seed).generate_state(4, np.uint64) */
void fs_seedseq_state(uint64_t seed, uint64_t out[4]);

/* np.random.default_rng(seed) (and np.random.PCG64(seed)) */
void fs_rng_seed(struct fs_rng *r, uint64_t seed);

/* PCG64.random_raw(): the next 64-bit output */
uint64_t fs_rng_next64(struct fs_rng *r);

/* Generator.random(): (next64 >> 11) * 2^-53 */
double fs_rng_double(struct fs_rng *r);

/* Generator.standard_normal() */
double fs_rng_standard_normal(struct fs_rng *r);

/* Generator.normal(loc, scale): loc + scale * standard_normal(), as NumPy computes it */
double fs_rng_normal(struct fs_rng *r, double loc, double scale);

#endif
