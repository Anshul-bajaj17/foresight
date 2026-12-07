/*
 * The AI's network, ported from fs/core.py (Net._fwd, Net._out, Net.__call__) at dce0abc.
 *
 * Each dot product is summed over the inputs, first to last, from 0.0, and the bias added after it
 * (PLAN.md 6.5). The weights are also kept transposed (made once), so that all of a layer's outputs are
 * summed together, input by input: each output's sum takes the same steps in the same order, so the bits
 * are those of summing one output at a time, and the compiler may use vector instructions across outputs.
 */
#define _POSIX_C_SOURCE 200809L
#include "net.h"

#include <pthread.h>

#include "fs_const.h"         /* the weights FS_W0 ... FS_B2 (src/common/fs_weights.c): W[outputs][inputs] */
#include "fs_math.h"

#define NHID 96

static double W0T[NOBS][NHID], W1T[NHID][NHID], W2T[NHID][2];
static pthread_once_t once = PTHREAD_ONCE_INIT;

static void transpose(void)
{
    for (int i = 0; i < NHID; i++) {
        for (int j = 0; j < NOBS; j++) W0T[j][i] = FS_W0[i][j];
        for (int j = 0; j < NHID; j++) W1T[j][i] = FS_W1[i][j];
    }
    for (int c = 0; c < 2; c++)
        for (int j = 0; j < NHID; j++) W2T[j][c] = FS_W2[c][j];
}

void fs_net(const double obs[NOBS], double u[2])
{
    double h0[NOBS], a[NHID], h1[NHID], h2[NHID], z[2], t[2];
    pthread_once(&once, transpose);
    /* hs = [(X - IN_OFF) / IN_SCL] */
    for (int j = 0; j < NOBS; j++) h0[j] = (obs[j] - FS_IN_OFF[j]) / FS_IN_SCL[j];
    /* np.tanh(hs[-1] @ W[k].T + b[k]): each dot product summed first to last, then the bias */
    for (int i = 0; i < NHID; i++) a[i] = 0.0;
    for (int j = 0; j < NOBS; j++) {
        double hj = h0[j];
        for (int i = 0; i < NHID; i++) a[i] += hj * W0T[j][i];
    }
    for (int i = 0; i < NHID; i++) a[i] = a[i] + FS_B0[i];
    fs_tanh_n(a, h1, NHID);
    for (int i = 0; i < NHID; i++) a[i] = 0.0;
    for (int j = 0; j < NHID; j++) {
        double hj = h1[j];
        for (int i = 0; i < NHID; i++) a[i] += hj * W1T[j][i];
    }
    for (int i = 0; i < NHID; i++) a[i] = a[i] + FS_B1[i];
    fs_tanh_n(a, h2, NHID);
    double z0 = 0.0, z1 = 0.0;
    for (int j = 0; j < NHID; j++) {
        z0 += h2[j] * W2T[j][0];
        z1 += h2[j] * W2T[j][1];
    }
    z[0] = z0 + FS_B2[0];
    z[1] = z1 + FS_B2[1];
    /* np.stack([0.5 * t[..., 0], 6.0 * t[..., 1] - 4.0], -1) with t = np.tanh(z) */
    fs_tanh_n(z, t, 2);
    u[0] = 0.5 * t[0];
    u[1] = 6.0 * t[1] - 4.0;
}
