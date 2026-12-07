/*
 * H5 (PLAN.md 9.1): the network against the reference on the 10,000 recorded rows of
 * build/data/h5_net.bin (tools/record_inputs.py model): single observations (the AI's command, its
 * predicted drive) and rows of batches (the futures), outputs within 1e-13. The reference multiplies the
 * matrices with OpenBLAS; the port sums each dot product over the inputs, first to last (PLAN.md 6.5), so
 * the last bits may differ; the count of identical rows is printed.
 *
 * Also the constants: the SHA-256 that tools/export_constants.py wrote (FS_CONST_SHA256), recomputed here
 * from the values the C build holds.
 *
 *   test_net [build/data/h5_net.bin]
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fs_const.h"
#include "net.h"
#include "sha256.h"
#include "test.h"

#define COLS 20

static void put_d(struct fs_sha256 *s, const double *v, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint64_t u;
        unsigned char b[8];
        memcpy(&u, &v[i], 8);
        for (int k = 0; k < 8; k++) b[k] = (unsigned char)(u >> (8 * k));
        fs_sha256_update(s, b, 8);
    }
}

static void put_i(struct fs_sha256 *s, int64_t v)
{
    unsigned char b[8];
    for (int k = 0; k < 8; k++) b[k] = (unsigned char)((uint64_t)v >> (8 * k));
    fs_sha256_update(s, b, 8);
}

/* The order of tools/export_constants.py: SCALARS, ARRAYS, WEIGHTS */
static void const_digest(char hex[65])
{
    struct fs_sha256 s;
    fs_sha256_init(&s);
#define D(name) put_d(&s, &(name), 1)
#define I(name) put_i(&s, (name))
#define A(name) put_d(&s, (const double *)(name), sizeof(name) / sizeof(double))
    D(FS_G); D(FS_FRONT); D(FS_REAR); D(FS_HALF_W); D(FS_LANE_HALF); D(FS_ONC_Y); D(FS_ROAD_LEFT); D(FS_NO_PARK);
    D(FS_PED_R); D(FS_ABSENT_PED); D(FS_ABSENT_PDX); D(FS_ABSENT_PY); D(FS_ABSENT_PVX); D(FS_ABSENT_PVY);
    D(FS_NO_ONC_DX); D(FS_NO_ONC_V);
    D(FS_NOM_M); D(FS_NOM_IZ); D(FS_NOM_LF); D(FS_NOM_LR); D(FS_NOM_H); D(FS_NOM_CF); D(FS_NOM_CR);
    D(FS_NOM_TAU_D); D(FS_NOM_DDOT_MAX); D(FS_NOM_DMAX); D(FS_NOM_TAU_A); D(FS_NOM_AMIN); D(FS_NOM_AMAX);
    D(FS_NOM_BRAKE_FRONT); D(FS_NOM_L);
    I(FS_ZN); D(FS_RMAX); I(FS_ZONE_LAT); D(FS_K_US); D(FS_DT); I(FS_SENSOR_LAT); D(FS_RANGE); D(FS_TRACK_E0);
    D(FS_TRACK_TAU);
    D(FS_RULE_W_PATH); D(FS_SEG_DR); D(FS_SEG_DY); D(FS_GATE_X); D(FS_GATE_Y); D(FS_X_MAX); D(FS_HIST);
    D(FS_VLAT_MAX); D(FS_VLAT_MIN); D(FS_WIN); I(FS_N_TICKS);
    I(FS_DEV_N); D(FS_SIG_Y); D(FS_SIG_PSI); D(FS_DEV_RMAX); D(FS_OBJ_R);
    D(FS_DZ); I(FS_NEXT); I(FS_ZE); D(FS_CL_DR); I(FS_CL_W); D(FS_HIST_T); D(FS_AGE_CAP); D(FS_STEP);
    D(FS_HORIZON); I(FS_NH); D(FS_RIDGE); D(FS_ENV_MARGIN); D(FS_ENV_FRAC); D(FS_MOV_THR); D(FS_MOV_K);
    I(FS_MOV_N); D(FS_MOV_ONC); I(FS_DEV_OFF); I(FS_ENV_BACK); D(FS_OUT_MARGIN); D(FS_JUMP_X); D(FS_JUMP_Y);
    D(FS_GAP_T); I(FS_NF); D(FS_KNOWN_GX); D(FS_KNOWN_GY); D(FS_X_W_PATH);
    D(FS_P); D(FS_L); D(FS_LF); D(FS_T_VALID); D(FS_WATCHDOG);
    A(FS_IN_OFF); A(FS_IN_SCL); A(FS_Z_EDGES); A(FS_Z_CEN); A(FS_RAYS); A(FS_SIN_E); A(FS_COS_E); A(FS_COS_C);
    A(FS_SIN_C); A(FS_PERT_DY); A(FS_PERT_DP); A(FS_ZE_CEN); A(FS_RAYS_E); A(FS_STOP_LINES); A(FS_ENV_ABS);
    A(FS_W0); A(FS_B0); A(FS_W1); A(FS_B1); A(FS_W2); A(FS_B2); A(FS_A_ELM); A(FS_B_ELM);
#undef D
#undef I
#undef A
    fs_sha256_hex(&s, hex);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build/data/h5_net.bin";
    FILE *f = fopen(path, "rb");
    double row[COLS], worst = 0.0;
    long n = 0, exact = 0;
    char hex[65];

    const_digest(hex);
    snprintf(t_context, sizeof t_context, "constants: %s, generated %s", hex, FS_CONST_SHA256);
    T_CHECK(strcmp(hex, FS_CONST_SHA256) == 0);
    if (!f) { perror(path); return 2; }
    while (fread(row, sizeof(double), COLS, f) == COLS) {
        double u[2];
        n++;
        snprintf(t_context, sizeof t_context, "row %ld", n - 1);
        fs_net(row, u);
        for (int i = 0; i < 2; i++) {
            T_CHECK(fabs(u[i] - row[18 + i]) <= 1e-13);
            worst = fmax(worst, fabs(u[i] - row[18 + i]));
        }
        exact += u[0] == row[18] && u[1] == row[19];
    }
    fclose(f);
    t_context[0] = '\0';
    T_CHECK(n == 10000);
    printf("H5: constants' SHA-256 %s; %ld rows, %ld identical to the reference bit for bit; largest difference %.3g\n",
           strcmp(hex, FS_CONST_SHA256) == 0 ? "matches" : "DIFFERS", n, exact, worst);
    return t_report("test_net (H5)");
}
