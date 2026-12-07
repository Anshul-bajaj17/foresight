/*
 * tanh as NumPy 2.5.5 computes it for float64 on this project's hosts (x86_64 with AVX2 and FMA3:
 * NumPy's "X86_V3" dispatch target): simd_tanh_f64 in numpy/_core/src/umath/loops_hyperbolic.dispatch.cpp.src,
 * ported to scalar C. The Python reference ran np.tanh through it (the network, the vehicle model's tyres,
 * the reflex and its fit), so this port gives the reference's bits; the host test H2t checks that it is
 * identical to np.tanh. It is NumPy's own function, not the C library's tanh nor musl's (H2, which compares the
 * other functions with the host's C library, leaves tanh out).
 *
 * The algorithm and the table are NumPy's (converted by NumPy from Intel SVML, svml_z0_tanh_d_la.s), under
 * NumPy's BSD licence (src/rng/numpy/LICENSE-numpy.txt and src/math/LICENSE-numpy-svml.txt) and Intel's notice
 * on svml_z0_tanh_d_la.s (Copyright (C) 2023 Intel Corporation, BSD-3-Clause: src/math/LICENSE-intel-svml.txt);
 * src/math/SOURCE.md says where each file comes from. As there:
 * |x| is split into 16 intervals by its exponent and top mantissa bit; on each, tanh(|x|) is a polynomial of
 * degree 16 in y = |x| - B, evaluated by Horner's rule with fused multiply-adds; |x| > 1.5 * 2^1023 and
 * infinities give 1; the sign is copied from x; NaN gives NaN.
 *
 * Fused multiply-adds are required: the function is compiled for the FMA instruction set,
 * and every fma() is one instruction with one rounding, as in NumPy.
 */
#include <immintrin.h>
#include <stdint.h>
#include <string.h>

#include "fs_math.h"

/* lut18x16 of NumPy's simd_tanh_f64, unchanged: per interval, B, then c0 to c16 */
static const uint64_t lut18x16[16 * 18] = {
    /*  0 */ 0x0ull, 0x0ull, 0x3ff0000000000000ull, 0xbbf0b3ea3fdfaa19ull, 0xbfd5555555555555ull, 0xbce6863ee44ed636ull,
             0x3fc1111111112ab5ull, 0xbda1ea19ddddb3b4ull, 0xbfaba1ba1990520bull, 0xbe351ca7f096011full, 0x3f9664f94e6ac14eull, 0xbea8c4c1fd7852feull,
             0xbf822404577aa9ddull, 0xbefdd99a221ed573ull, 0x3f6e3be689423841ull, 0xbf2a1306713a4f3aull, 0xbf55d7e76dc56871ull, 0x3f35e67ab76a26e7ull,
    /*  1 */ 0x3fcc000000000000ull, 0x3fcb8fd0416a7c92ull, 0x3fee842ca3f08532ull, 0xbfca48aaeb53bc21ull, 0xbfd183afc292ba11ull, 0x3fc04dcd0476c75eull,
             0x3fb5c19efdfc08adull, 0xbfb0b8df995ce4dfull, 0xbf96e37bba52f6fcull, 0x3f9eaaf3320c3851ull, 0xbf94d3343bae39ddull, 0xbfccce16b1046f13ull,
             0x403d8b07f7a82aa3ull, 0x4070593a3735bab4ull, 0xc0d263511f5baac1ull, 0xc1045e509116b066ull, 0x41528c38809c90c7ull, 0x41848ee0627d8206ull,
    /*  2 */ 0x3fd4000000000000ull, 0x3fd35f98a0ea650eull, 0x3fed11574af58f1bull, 0xbfd19921f4329916ull, 0xbfcc1a4b039c9bfaull, 0x3fc43d3449a80f08ull,
             0x3fa74c98dc34fbacull, 0xbfb2955cf41e8164ull, 0x3ecff7df18455399ull, 0x3f9cf823fe761fc1ull, 0xbf7bc748e60df843ull, 0xbf81a16f224bb7b6ull,
             0xbf9f44ab92fbab0aull, 0xbfccab654e44835eull, 0x40169f73b15ebe5cull, 0x4041fab9250984ceull, 0xc076d57fb5190b02ull, 0xc0a216d618b489ecull,
    /*  3 */ 0x3fdc000000000000ull, 0x3fda5729ee488037ull, 0x3fea945b9c24e4f9ull, 0xbfd5e0f09bef8011ull, 0xbfc16e1e6d8d0be6ull, 0x3fc5c26f3699b7e7ull,
             0xbf790d6a8eff0a77ull, 0xbfaf9d05c309f7c6ull, 0x3f97362834d33a4eull, 0x3f9022271754ff1full, 0xbf8c89372b43ba85ull, 0xbf62cbf00406bc09ull,
             0x3fb2eac604473d6aull, 0x3fd13ed80037dbacull, 0xc025c1dd41cd6cb5ull, 0xc0458d090ec3de95ull, 0x4085f09f888f8adaull, 0x40a5b89107c8af4full,
    /*  4 */ 0x3fe4000000000000ull, 0x3fe1bf47eabb8f95ull, 0x3fe6284c3374f815ull, 0xbfd893b59c35c882ull, 0xbf92426c751e48a2ull, 0x3fc1a686f6ab2533ull,
             0xbfac3c021789a786ull, 0xbf987d27ccff4291ull, 0x3f9e7f8380184b45ull, 0xbf731fe77c9c60afull, 0xbf8129a092de747aull, 0x3f75b29bb02cf69bull,
             0x3f45f87d903aaac8ull, 0xbf6045b9076cc487ull, 0xbf58fd89fe05e0d1ull, 0xbf74949d60113d63ull, 0x3fa246332a2fcba5ull, 0x3fb69d8374520edaull,
    /*  5 */ 0x3fec000000000000ull, 0x3fe686650b8c2015ull, 0x3fe02500a09f8d6eull, 0xbfd6ba7cb7576538ull, 0x3fb4f152b2bad124ull, 0x3faf203c316ce730ull,
             0xbfae2196b7326859ull, 0x3f8b2ca62572b098ull, 0x3f869543e7c420d4ull, 0xbf84a6046865ec7dull, 0x3f60c85b4d538746ull, 0x3f607df0f9f90c17ull,
             0xbf5e104671036300ull, 0x3f2085ee7e8ac170ull, 0x3f73f7af01d5af7aull, 0x3f7c9fd6200d0adeull, 0xbfb29d851a896fcdull, 0xbfbded519f981716ull,
    /*  6 */ 0x3ff4000000000000ull, 0x3feb2523bb6b2deeull, 0x3fd1f25131e3a8c0ull, 0xbfce7291743d7555ull, 0x3fbbba40cbef72beull, 0xbf89c7a02788557cull,
             0xbf93a7a011ff8c2aull, 0x3f8f1cf6c7f5b00aull, 0xbf7326bd4914222aull, 0xbf4ca3f1f2b9192bull, 0x3f5be9392199ec18ull, 0xbf4b852a6e0758d5ull,
             0x3f19bc98ddf0f340ull, 0x3f23524622610430ull, 0xbf1e40bdead17e6bull, 0x3f02cd40e0ad0a9full, 0x3ed9065ae369b212ull, 0xbef02d288b5b3371ull,
    /*  7 */ 0x3ffc000000000000ull, 0x3fee1fbf97e33527ull, 0x3fbd22ca1c24a139ull, 0xbfbb6d85a01efb80ull, 0x3fb01ba038be6a3dull, 0xbf98157e26e0d541ull,
             0x3f6e4709c7e8430eull, 0x3f60379811e43dd5ull, 0xbf5fc15b0a9d98faull, 0x3f4c77dee0afd227ull, 0xbf2a0c68a4489f10ull, 0xbf0078c63d1b8445ull,
             0x3f0d4304bc9246e8ull, 0xbeff12a6626911b4ull, 0x3ee224cd6c4513e5ull, 0xbe858ab8e019f311ull, 0xbeb8e1ba4c98a030ull, 0x3eb290981209c1a6ull,
    /*  8 */ 0x4004000000000000ull, 0x3fef9258260a71c2ull, 0x3f9b3afe1fba5c76ull, 0xbf9addae58c7141aull, 0x3f916df44871efc8ull, 0xbf807b55c1c7d278ull,
             0x3f67682afa611151ull, 0xbf4793826f78537eull, 0x3f14cffcfa69fbb6ull, 0x3f04055bce68597aull, 0xbf00462601dc2faaull, 0x3eec12eadd55be7aull,
             0xbed13c415f7b9d41ull, 0x3eab9008bca408afull, 0xbe24b645e68eeaa3ull, 0xbe792fa6323b7cf8ull, 0x3e6ffd0766ad4016ull, 0xbe567e924bf5ff6eull,
    /*  9 */ 0x400c000000000000ull, 0x3feff112c63a9077ull, 0x3f6dd37d19b22b21ull, 0xbf6dc59376c7aa19ull, 0x3f63c6869dfc8870ull, 0xbf53a18d5843190full,
             0x3f3ef2ee77717cbfull, 0xbf2405695e36240full, 0x3f057e48e5b79d10ull, 0xbee2bf0cb4a71647ull, 0x3eb7b6a219dea9f4ull, 0xbe6fa600f593181bull,
             0xbe722b8d9720cdb0ull, 0x3e634df71865f620ull, 0xbe4abfebfb72bc83ull, 0x3e2df04d67876402ull, 0xbe0c63c29f505f5bull, 0x3de3f7f7de6b0eb6ull,
    /* 10 */ 0x4014000000000000ull, 0x3fefff419668df11ull, 0x3f27ccec13a9ef96ull, 0xbf27cc5e74677410ull, 0x3f1fb9aef915d828ull, 0xbf0fb6bbc89b1a5bull,
             0x3ef95a4482f180b7ull, 0xbee0e08de39ce756ull, 0x3ec33b66d7d77264ull, 0xbea31eaafe73efd5ull, 0x3e80cbcc8d4c5c8aull, 0xbe5a3c935dce3f7dull,
             0x3e322666d739bec0ull, 0xbe05bb1bcf83ca73ull, 0x3dd51c38f8695ed3ull, 0xbd95c72be95e4d2cull, 0xbd7fab216b9e0e49ull, 0x3d69ed18bae3ebbcull,
    /* 11 */ 0x401c000000000000ull, 0x3feffffc832750f2ull, 0x3ecbe6c3f33250aeull, 0xbecbe6c0e8b4cc87ull, 0x3ec299d1e27c6e11ull, 0xbeb299c9c684a963ull,
             0x3e9dc2c27da3b603ull, 0xbe83d709ba5f714eull, 0x3e66ac4e578b9b10ull, 0xbe46abb02c4368edull, 0x3e2425bb231a5e29ull, 0xbe001c6d95e3ae96ull,
             0x3dd76a553d7e7918ull, 0xbdaf2ac143fb6762ull, 0x3d8313ac38c6832bull, 0xbd55a89c30203106ull, 0x3d2826b62056aa27ull, 0xbcf7534c4f3dfa71ull,
    /* 12 */ 0x4024000000000000ull, 0x3feffffffdc96f35ull, 0x3e41b4865394f75full, 0xbe41b486526b0565ull, 0x3e379b5ddcca334cull, 0xbe279b5dd4fb3d01ull,
             0x3e12e2afd9f7433eull, 0xbdf92e3fc5ee63e0ull, 0x3ddcc74b8d3d5c42ull, 0xbdbcc749ca8079ddull, 0x3d9992a4beac8662ull, 0xbd74755a00ea1fd3ull,
             0x3d4de0fa59416a39ull, 0xbd23eae52a3dbf57ull, 0x3cf7787935626685ull, 0xbccad6b3bb9eff65ull, 0x3ca313e31762f523ull, 0xbc730b73f1eaff20ull,
    /* 13 */ 0x402c000000000000ull, 0x3fefffffffffcf58ull, 0x3d8853f01bda5f28ull, 0xbd8853f01bef63a4ull, 0x3d8037f57bc62c9aull, 0xbd7037f57ae72aa6ull,
             0x3d59f320348679baull, 0xbd414cc030f2110eull, 0x3d23c589137f92b4ull, 0xbd03c5883836b9d2ull, 0x3ce191ba5ed3fb67ull, 0xbcbc1c6c063bb7acull,
             0x3c948716cf3681b4ull, 0xbc6b5e3e9ca0955eull, 0x3c401ffc49c6bc29ull, 0xbc12705ccd3dd884ull, 0x3bea37aa21895319ull, 0xbbba2cff8135d462ull,
    /* 14 */ 0x4034000000000000ull, 0x3ff0000000000000ull, 0x3c73953c0197ef58ull, 0xbc73955be519be31ull, 0x3c6a2d4b50a2cff7ull, 0xbc5a2ca2bba78e86ull,
             0x3c44b61d9bbcc940ull, 0xbc2ba022e8d82a87ull, 0x3c107f8e2c8707a1ull, 0xbbf07a5416264aecull, 0x3bc892450bad44c4ull, 0xbba3be9a4460fe00ull,
             0x3b873f9f2d2fda99ull, 0xbb5eca68e2c1ba2eull, 0xbabf0b21acfa52abull, 0xba8e0a4c47ae75f5ull, 0x3ae5c7f1fd871496ull, 0xbab5a71b5f7d9035ull,
    /* 15 */ 0x0ull, 0x3ff0000000000000ull, 0x0ull, 0x0ull, 0x0ull, 0x0ull,
             0x0ull, 0x0ull, 0x0ull, 0x0ull, 0x0ull, 0x0ull,
             0x0ull, 0x0ull, 0x0ull, 0x0ull, 0x0ull, 0x0ull,
};

static uint64_t bits(double d)
{
    uint64_t u;
    memcpy(&u, &d, 8);
    return u;
}

static double dbl(uint64_t u)
{
    double d;
    memcpy(&d, &u, 8);
    return d;
}

__attribute__((target("fma"))) double fs_tanh(double x)
{
    uint64_t ux = bits(x);
    int64_t ndnan = (int64_t)(ux & 0x7ff8000000000000ull);
    int special = ndnan <= 0x7fe0000000000000ll;          /* else |x| > HUGE_THRESHOLD, an infinity or NaN */
    /* NumPy clamps the upper 32 bits of (ndnan - 0x3fc0000000000000) to [0, 0x780000] as int32 and shifts
       the 64-bit word right by 51: the same as clamping (ndnan - 0x3fc0000000000000) >> 51 to [0, 15]. */
    int64_t k = (ndnan - 0x3fc0000000000000ll) / (1ll << 51);
    int idx = k < 0 ? 0 : k > 15 ? 15 : (int)k;
    const uint64_t *e = lut18x16 + idx * 18;
    double y = dbl(ux & 0x7fffffffffffffffull) - dbl(e[0]);
    double r = __builtin_fma(dbl(e[17]), y, dbl(e[16]));
    for (int j = 15; j >= 1; j--) r = __builtin_fma(r, y, dbl(e[j]));
    if (!special) r = 1.0;
    r = dbl(bits(r) | (ux & 0x8000000000000000ull));
    if (x != x) r = dbl(0x7ff8000000000000ull);       /* NPY_NAN */
    return r;
}

/*
 * fs_tanh_n: fs_tanh on n values, four at a time with the AVX2 and FMA instructions where the processor has
 * them. Each lane does the scalar function's operations in its order (the same interval, the same table
 * row, the same fused multiply-adds, the same special cases), so every result has the scalar's bits; H2t
 * checks it on all its inputs.
 */
__attribute__((target("avx2,fma"))) static void tanh4(const double *x, double *y)
{
    const __m256i expmask = _mm256_set1_epi64x(0x7ff8000000000000ll);
    const __m256i huge = _mm256_set1_epi64x(0x7fe0000000000000ll);
    const __m256i off = _mm256_set1_epi64x(0x3fc0000000000000ll);
    const __m256i fifteen = _mm256_set1_epi64x(15);
    const __m256i signbit = _mm256_set1_epi64x((long long)0x8000000000000000ull);
    const __m256i zero = _mm256_setzero_si256();
    const double *tab = (const double *)(const void *)lut18x16;
    __m256d vx = _mm256_loadu_pd(x);
    __m256i ux = _mm256_castpd_si256(vx);
    __m256i ndnan = _mm256_and_si256(ux, expmask);
    __m256i big = _mm256_cmpgt_epi64(ndnan, huge);                 /* not special: |x| huge, inf or NaN */
    /* idx = clamp((ndnan - 0x3fc0000000000000) / 2^51, 0, 15), the division truncating toward zero */
    __m256i num = _mm256_sub_epi64(ndnan, off);
    __m256i neg = _mm256_cmpgt_epi64(zero, num);
    __m256i k = _mm256_andnot_si256(neg, _mm256_srli_epi64(num, 51));
    k = _mm256_blendv_epi8(k, fifteen, _mm256_cmpgt_epi64(k, fifteen));
    __m256i base = _mm256_add_epi64(_mm256_slli_epi64(k, 4), _mm256_slli_epi64(k, 1));   /* k * 18 */
    __m256d ax = _mm256_castsi256_pd(_mm256_andnot_si256(signbit, ux));
    __m256d yv = _mm256_sub_pd(ax, _mm256_i64gather_pd(tab, base, 8));
    __m256d r = _mm256_fmadd_pd(_mm256_i64gather_pd(tab, _mm256_add_epi64(base, _mm256_set1_epi64x(17)), 8), yv,
                                _mm256_i64gather_pd(tab, _mm256_add_epi64(base, _mm256_set1_epi64x(16)), 8));
    for (int j = 15; j >= 1; j--)
        r = _mm256_fmadd_pd(r, yv, _mm256_i64gather_pd(tab, _mm256_add_epi64(base, _mm256_set1_epi64x(j)), 8));
    r = _mm256_blendv_pd(r, _mm256_set1_pd(1.0), _mm256_castsi256_pd(big));
    r = _mm256_castsi256_pd(_mm256_or_si256(_mm256_castpd_si256(r), _mm256_and_si256(ux, signbit)));
    __m256d isnan = _mm256_cmp_pd(vx, vx, _CMP_UNORD_Q);
    r = _mm256_blendv_pd(r, _mm256_castsi256_pd(_mm256_set1_epi64x(0x7ff8000000000000ll)), isnan);
    _mm256_storeu_pd(y, r);
}

void fs_tanh_n(const double *x, double *y, int n)
{
    int i = 0;
    if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma"))
        for (; i + 4 <= n; i += 4) tanh4(x + i, y + i);
    for (; i < n; i++) y[i] = fs_tanh(x[i]);
}
