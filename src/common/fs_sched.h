/*
 * The AI's timing, as the reference computes it (fs/drivers.py Driver.tick at dce0abc), shared by the
 * AI (when to read an observation), the loop (when an output is released) and the simulator in step
 * mode (when to wait for whom).
 *
 * Every time is a double computed with the reference's expressions: tick k is at t = k * DT; the AI's
 * cycles are at next_cycle = phase, then next_cycle += P (accumulated, not multiplied); a cycle is due
 * at the first tick with t >= next_cycle - 1e-9; its output is released at the first tick with
 * next_cycle + L <= t + 1e-9 (PLAN.md 1.5, 1.6).
 *
 * The AI's death (PLAN.md 4.2, decision 19): an AI that is dead at a tick does nothing in it. From the
 * first tick at or after the kill time until the restart time it starts no cycle, and outputs it has not
 * yet released are lost. The reference's code differs only when a cycle's time falls in the kill's tick
 * but before the kill time: it still runs that cycle and releases its output during the outage.
 */
#ifndef FS_SCHED_H
#define FS_SCHED_H

#include "fs_const.h"

/* t = k * DT */
static inline double fs_tick_time(int k)
{
    return (double)k * FS_DT;
}

/* while t >= self.next_cycle - 1e-9 */
static inline int fs_cycle_due(double t, double next_cycle)
{
    return t >= next_cycle - 1e-9;
}

/* while self.pending and self.pending[0][0] <= t + 1e-9 */
static inline int fs_release_due(double t_release, double t)
{
    return t_release <= t + 1e-9;
}

/* the first tick k >= 0 at which pred(t = k * DT) holds; pred must be monotonic in t */
static inline int fs_first_tick_cycle(double next_cycle)
{
    int k = (int)(next_cycle / FS_DT) - 3;
    if (k < 0) k = 0;
    while (k > 0 && fs_cycle_due(fs_tick_time(k - 1), next_cycle)) k--;
    while (!fs_cycle_due(fs_tick_time(k), next_cycle)) k++;
    return k;
}

static inline int fs_first_tick_release(double t_release)
{
    int k = (int)(t_release / FS_DT) - 3;
    if (k < 0) k = 0;
    while (k > 0 && fs_release_due(t_release, fs_tick_time(k - 1))) k--;
    while (!fs_release_due(t_release, fs_tick_time(k))) k++;
    return k;
}

/* the first tick whose time is at or after t (if t >= self.t_kill) */
static inline int fs_first_tick_at(double t)
{
    int k = (int)(t / FS_DT) - 3;
    if (k < 0) k = 0;
    while (k > 0 && fs_tick_time(k - 1) >= t) k--;
    while (!(fs_tick_time(k) >= t)) k++;
    return k;
}

/* Python's round() of a double (half to even), for |x| < 2^52, without the C library */
static inline double fs_round_even(double x)
{
    const double c = 0x1p52;
    if (x >= 0) return (x + c) - c;
    return -((-x + c) - c);
}

#endif
