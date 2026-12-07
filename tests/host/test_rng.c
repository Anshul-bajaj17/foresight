/*
 * H1 (PLAN.md 9.1): the port of NumPy's generator against NumPy 2.5.5, for the 100 seeds of
 * tests/data/h1_rng.txt (tools/record_inputs.py rng):
 *   - SeedSequence(seed).generate_state(4, uint64), word for word;
 *   - the first 100,000 raw outputs of PCG64(seed), by SHA-256;
 *   - the first 100,000 standard normals: identical, by SHA-256 with the tail draws set to zero, and
 *     the tail draws (|z| >= the ziggurat's r) at the same places and within one ulp each;
 *   - 1,000 normal(0.3, 0.05) and 1,000 random() of a fresh generator, by SHA-256.
 *
 *   test_rng [tests/data/h1_rng.txt]
 */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs_rng.h"
#include "sha256.h"
#include "test.h"

#define N_RAW    100000
#define N_NORMAL 100000
#define N_SMALL  1000
#define MAX_TAIL 1000
#define NOR_R    3.6541528853610087963519472518

static double z[N_NORMAL];

static void put_u64(struct fs_sha256 *s, uint64_t v)
{
    unsigned char b[8];
    for (int i = 0; i < 8; i++) b[i] = (unsigned char)(v >> (8 * i));   /* little-endian, as '<u8' */
    fs_sha256_update(s, b, 8);
}

static void put_f64(struct fs_sha256 *s, double d)
{
    uint64_t v;
    memcpy(&v, &d, 8);
    put_u64(s, v);
}

/* distance in units in the last place between two finite doubles */
static uint64_t ulps(double a, double b)
{
    int64_t ia, ib;
    memcpy(&ia, &a, 8);
    memcpy(&ib, &b, 8);
    if (ia < 0) ia = INT64_MIN - ia;
    if (ib < 0) ib = INT64_MIN - ib;
    return ia > ib ? (uint64_t)ia - (uint64_t)ib : (uint64_t)ib - (uint64_t)ia;
}

struct expect {
    uint64_t seed, state[4];
    char raw[65], normal_masked[65], normal_loc[65], random[65];
    int ntail;
    long tail_i[MAX_TAIL];
    double tail_v[MAX_TAIL];
};

/* Reads the next block; returns 1, or 0 at the end of the file. */
static int read_block(FILE *f, struct expect *e)
{
    char line[256];
    int have = 0;
    e->ntail = 0;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, "seed %" SCNu64, &e->seed) == 1) {
            have = 1;
        } else if (sscanf(line, "state %" SCNx64 " %" SCNx64 " %" SCNx64 " %" SCNx64, &e->state[0], &e->state[1],
                          &e->state[2], &e->state[3]) == 4) {
        } else if (sscanf(line, "raw %64s", e->raw) == 1) {
        } else if (sscanf(line, "normal_masked %64s", e->normal_masked) == 1) {
        } else if (strncmp(line, "tails ", 6) == 0) {
        } else if (strncmp(line, "tail ", 5) == 0) {
            char *end;
            if (e->ntail >= MAX_TAIL) { fprintf(stderr, "too many tail draws\n"); exit(2); }
            e->tail_i[e->ntail] = strtol(line + 5, &end, 10);
            e->tail_v[e->ntail] = strtod(end, NULL);     /* hexadecimal float, exact */
            e->ntail++;
        } else if (sscanf(line, "normal_loc %64s", e->normal_loc) == 1) {
        } else if (sscanf(line, "random %64s", e->random) == 1) {
        } else if (strncmp(line, "end", 3) == 0) {
            return have;
        } else {
            fprintf(stderr, "bad line: %s", line);
            exit(2);
        }
    }
    return 0;
}

static void sha_selftest(void)
{
    struct fs_sha256 s;
    char hex[65];
    fs_sha256_init(&s);
    fs_sha256_update(&s, "abc", 3);
    fs_sha256_hex(&s, hex);
    snprintf(t_context, sizeof t_context, "SHA-256 of \"abc\"");
    T_CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "tests/data/h1_rng.txt";
    FILE *f = fopen(path, "r");
    static struct expect e;
    int seeds = 0;
    long tails = 0, tail_ulp1 = 0;

    if (!f) { perror(path); return 2; }
    sha_selftest();
    while (read_block(f, &e)) {
        struct fs_rng r;
        struct fs_sha256 s;
        char hex[65];
        uint64_t st[4];
        int nt = 0;

        seeds++;
        snprintf(t_context, sizeof t_context, "seed %" PRIu64, e.seed);
        fs_seedseq_state(e.seed, st);
        for (int i = 0; i < 4; i++) T_CHECK(st[i] == e.state[i]);

        fs_rng_seed(&r, e.seed);
        fs_sha256_init(&s);
        for (int i = 0; i < N_RAW; i++) put_u64(&s, fs_rng_next64(&r));
        fs_sha256_hex(&s, hex);
        T_CHECK(strcmp(hex, e.raw) == 0);

        fs_rng_seed(&r, e.seed);
        for (int i = 0; i < N_NORMAL; i++) z[i] = fs_rng_standard_normal(&r);
        fs_sha256_init(&s);
        for (int i = 0; i < N_NORMAL; i++) {
            if (fabs(z[i]) >= NOR_R) {
                int ok = nt < e.ntail && e.tail_i[nt] == i;
                T_CHECK(ok);
                if (ok) {
                    uint64_t d = ulps(z[i], e.tail_v[nt]);
                    T_CHECK(d <= 1);
                    tail_ulp1 += d == 1;
                }
                nt++;
                put_f64(&s, 0.0);
            } else {
                put_f64(&s, z[i]);
            }
        }
        T_CHECK(nt == e.ntail);
        tails += nt;
        fs_sha256_hex(&s, hex);
        T_CHECK(strcmp(hex, e.normal_masked) == 0);

        fs_rng_seed(&r, e.seed);
        fs_sha256_init(&s);
        for (int i = 0; i < N_SMALL; i++) put_f64(&s, fs_rng_normal(&r, 0.3, 0.05));
        fs_sha256_hex(&s, hex);
        T_CHECK(strcmp(hex, e.normal_loc) == 0);

        fs_rng_seed(&r, e.seed);
        fs_sha256_init(&s);
        for (int i = 0; i < N_SMALL; i++) put_f64(&s, fs_rng_double(&r));
        fs_sha256_hex(&s, hex);
        T_CHECK(strcmp(hex, e.random) == 0);
    }
    fclose(f);
    t_context[0] = '\0';
    T_CHECK(seeds == 100);
    printf("H1: %d seeds; %d raw outputs and %d normals each; %ld tail draws, %ld of them one ulp from NumPy's\n",
           seeds, N_RAW, N_NORMAL, tails, tail_ulp1);
    return t_report("test_rng (H1)");
}
