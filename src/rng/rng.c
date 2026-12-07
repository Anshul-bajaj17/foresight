/*
 * NumPy's random generator, ported from NumPy 2.5.5 (src/rng/numpy/SOURCE.md); see fs_rng.h.
 *
 *   - SeedSequence and _int_to_uint32_array: numpy/random/bit_generator.pyx (MIT: Melissa E. O'Neill and
 *     the NumPy Developers; src/rng/numpy/LICENSE-seedseq.txt);
 *   - PCG64 (setseq 128-bit LCG, XSL-RR output) and its seeding: numpy/random/src/pcg64/pcg64.h, pcg64.c
 *     and numpy/random/_pcg64.pyx (PCG: MIT, Melissa O'Neill, src/rng/numpy/LICENSE-pcg64.md; the notice of
 *     pcg64.h and pcg64.c, Melissa O'Neill and Robert Kern, src/rng/numpy/NOTICE-pcg64.txt);
 *   - random_standard_normal and random_normal: numpy/random/src/distributions/distributions.c, with the
 *     tables of ziggurat_constants.h (NumPy's BSD licence; the ziggurat from Julia, MIT;
 *     src/rng/numpy/LICENSE-distributions.md);
 *   - NumPy's random module as a whole, whose framework bit_generator.pyx, _pcg64.pyx and distributions.c belong
 *     to: NCSA and 3-clause BSD, Kevin Sheppard (src/rng/numpy/LICENSE-random.md).
 *
 * The arithmetic is NumPy's. Where NumPy calls the C library (npy_log1p and exp in the ziggurat's tail
 * and wedge tests) the port calls its own copies of musl's (src/math/), so a tail draw may differ from
 * NumPy's in the last bit (H1 allows one ulp there and requires every other draw to be identical).
 */
#include "fs_rng.h"

#include "fs_math.h"
#include "numpy/ziggurat_constants.h"

/* ---------------------------------------------------------------- SeedSequence (bit_generator.pyx) */

#define POOL_SIZE  4
#define INIT_A     0x43b0d7e5u
#define MULT_A     0x931e8875u
#define INIT_B     0x8b51f9ddu
#define MULT_B     0x58f38dedu
#define MIX_MULT_L 0xca01f9ddu
#define MIX_MULT_R 0x4973f715u
#define XSHIFT     16u

static uint32_t hashmix(uint32_t value, uint32_t *hash_const)
{
    value ^= *hash_const;
    *hash_const *= MULT_A;
    value *= *hash_const;
    value ^= value >> XSHIFT;
    return value;
}

static uint32_t mix(uint32_t x, uint32_t y)
{
    uint32_t result = MIX_MULT_L * x - MIX_MULT_R * y;
    result ^= result >> XSHIFT;
    return result;
}

void fs_seedseq_state(uint64_t seed, uint64_t out[4])
{
    uint32_t entropy[2], pool[POOL_SIZE], hash_const, words[8];
    int n = 0;

    /* _int_to_uint32_array: the integer's 32-bit words, lowest first; [0] for 0 */
    if (seed == 0) entropy[n++] = 0;
    while (seed > 0) {
        entropy[n++] = (uint32_t)(seed & 0xffffffffu);
        seed >>= 32;
    }

    /* mix_entropy (no spawn key, so the entropy is not padded) */
    hash_const = INIT_A;
    for (int i = 0; i < POOL_SIZE; i++) pool[i] = hashmix(i < n ? entropy[i] : 0u, &hash_const);
    for (int i_src = 0; i_src < POOL_SIZE; i_src++)
        for (int i_dst = 0; i_dst < POOL_SIZE; i_dst++)
            if (i_src != i_dst) pool[i_dst] = mix(pool[i_dst], hashmix(pool[i_src], &hash_const));
    /* (entropy words beyond the pool size: none, a seed has at most two) */

    /* generate_state(4, np.uint64): 8 words of 32 bits, read as little-endian 64-bit words */
    hash_const = INIT_B;
    for (int i_dst = 0; i_dst < 8; i_dst++) {
        uint32_t data_val = pool[i_dst % POOL_SIZE];
        data_val ^= hash_const;
        hash_const *= MULT_B;
        data_val *= hash_const;
        data_val ^= data_val >> XSHIFT;
        words[i_dst] = data_val;
    }
    for (int k = 0; k < 4; k++) out[k] = (uint64_t)words[2 * k] | (uint64_t)words[2 * k + 1] << 32;
}

/* ---------------------------------------------------------------- PCG64 (pcg64.h, pcg64.c, _pcg64.pyx) */

#define PCG_DEFAULT_MULTIPLIER_HIGH 2549297995355413924ULL
#define PCG_DEFAULT_MULTIPLIER_LOW  4865540595714422341ULL

static const fs_u128 PCG_MULT = ((fs_u128)PCG_DEFAULT_MULTIPLIER_HIGH << 64) | PCG_DEFAULT_MULTIPLIER_LOW;

static void step(struct fs_rng *r)
{
    r->state = r->state * PCG_MULT + r->inc;
}

void fs_rng_seed(struct fs_rng *r, uint64_t seed)
{
    uint64_t v[4];
    fs_u128 initstate, initseq;
    fs_seedseq_state(seed, v);
    initstate = ((fs_u128)v[0] << 64) | v[1];        /* pcg64_set_seed: seed = val[0:2], inc = val[2:4] */
    initseq = ((fs_u128)v[2] << 64) | v[3];
    r->state = 0;                                    /* pcg_setseq_128_srandom_r */
    r->inc = (initseq << 1u) | 1u;
    step(r);
    r->state += initstate;
    step(r);
}

uint64_t fs_rng_next64(struct fs_rng *r)
{
    uint64_t hi, lo;
    unsigned rot;
    step(r);                                         /* pcg_setseq_128_xsl_rr_64_random_r */
    hi = (uint64_t)(r->state >> 64);
    lo = (uint64_t)r->state;
    rot = (unsigned)(r->state >> 122u);
    return ((hi ^ lo) >> rot) | ((hi ^ lo) << ((-rot) & 63u));
}

double fs_rng_double(struct fs_rng *r)
{
    return (double)(fs_rng_next64(r) >> 11) * (1.0 / 9007199254740992.0);
}

/* ---------------------------------------------------------------- normal (distributions.c) */

double fs_rng_standard_normal(struct fs_rng *r)
{
    uint64_t rr;
    int sign;
    uint64_t rabs;
    int idx;
    double x, xx, yy;
    for (;;) {
        /* r = e3n52sb8 */
        rr = fs_rng_next64(r);
        idx = (int)(rr & 0xff);
        rr >>= 8;
        sign = (int)(rr & 0x1);
        rabs = (rr >> 1) & 0x000fffffffffffff;
        x = (double)rabs * wi_double[idx];
        if (sign & 0x1)
            x = -x;
        if (rabs < ki_double[idx])
            return x; /* 99.3% of the time return here */
        if (idx == 0) {
            for (;;) {
                /* Switch to 1.0 - U to avoid log(0.0), see GH 13361 */
                xx = -ziggurat_nor_inv_r * fs_log1p(-fs_rng_double(r));
                yy = -fs_log1p(-fs_rng_double(r));
                if (yy + yy > xx * xx)
                    return ((rabs >> 8) & 0x1) ? -(ziggurat_nor_r + xx)
                                               : ziggurat_nor_r + xx;
            }
        } else {
            if (((fi_double[idx - 1] - fi_double[idx]) * fs_rng_double(r) +
                 fi_double[idx]) < fs_exp(-0.5 * x * x))
                return x;
        }
    }
}

double fs_rng_normal(struct fs_rng *r, double loc, double scale)
{
    return loc + scale * fs_rng_standard_normal(r);
}
