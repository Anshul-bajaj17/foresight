/*
 * The AI's network (fs/core.py Net at dce0abc, weights in src/common/fs_weights.c): a multilayer
 * perceptron 18 -> 96 -> 96 -> 2 with tanh, observation -> (delta_cmd, a_cmd), where
 * delta_cmd = 0.5 tanh(z0) rad and a_cmd = 6 tanh(z1) - 4 m/s^2.
 *
 * The reference multiplies its matrices with OpenBLAS. Here each dot product is summed over the inputs,
 * first to last, and the bias added after it (PLAN.md 6.5); H5 shows how far the two differ.
 */
#ifndef FS_NET_H
#define FS_NET_H

#include "vehicle.h"

/* Net.__call__ on one observation */
void fs_net(const double obs[NOBS], double u[2]);

#endif
