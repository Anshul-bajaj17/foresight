/*
 * H9 (PLAN.md 9.1): foresight's loop tick against the reference, on every tick of the closed-loop runs
 * recorded by tools/record_inputs.py reflex (build/data/h9_runs.txt; per tick h9_<cls>_<seed>.bin: k, mode,
 * the applied command, the fast signals). The port's loop is driven with the run's recorded fast signals
 * and with what the reference released to it (h9_events.txt): each command of the AI, and each reflex,
 * as the reference's fit_reflex computed it (the cycle's record in h6_reflex.bin). It must give, on every
 * tick, the reference's mode, and its command within 1e-9 x max(1, |reference|).
 *
 * The runs cover every mode of the loop: the AI's command, the reflex, full braking, the AI's command
 * for a hazard outside the reflex, and the controlled stop (the AI killed in class kill, where the
 * reflex's validity and the stall run out); the test checks that each occurs.
 *
 * The recorded runs cross the boundaries of the AI's lateness and of the reflex's expiry only where the
 * reference's runs happen to, and none has the AI silent before its first command, so the test also
 * drives a synthetic run through every boundary, tick by tick (boundaries() below): the AI's lateness
 * (foresight), the AI alone's watchdog, before and after the first command, and the reflex's expiry.
 *
 * Two checks of the loop go beyond the reference (PLAN.md decisions 61 and 62), and synthetic runs test them:
 * a command that is not usable is rejected and counts as no command (hardening(), with a planted NaN), and
 * foresight's loop counts its AI late before its first command too, 150 ms after the AI's first cycle (the
 * scenario's phase), where the reference never does (boundaries() and never_commands()).
 *
 *   test_tick [build/data]
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs_sched.h"
#include "hold.h"
#include "reflex.h"
#include "reflex_data.h"
#include "reflex_tick.h"
#include "test.h"

#define TOL 1e-9
#define COLS 128
#define MAX_CYC 256
#define MAX_EV 4096

struct ev {
    int run, k, kind;                  /* kind 0: cmd, 1: reflex */
    int cyc;
    struct fs_cmd_pub cmd;
};

static struct ev evs[MAX_EV];
static int nev;
static const struct rx_rec *rec_of[RX_RUNS][MAX_CYC];
static struct rx_rec recs[RX_RUNS * MAX_CYC];
static struct fs_reflex rxbuf[2];          /* the reflex in use and the next one */

static int read_events(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[1024], kind[16];
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        struct ev e;
        char a[6][64];
        if (line[0] == '#') continue;
        memset(&e, 0, sizeof e);
        if (sscanf(line, "%d %d %15s", &e.run, &e.k, kind) != 3 || nev >= MAX_EV || e.run < 0 || e.run >= RX_RUNS) {
            fclose(f);
            return -1;
        }
        if (strcmp(kind, "reflex") == 0) {
            e.kind = 1;
            if (sscanf(line, "%*d %*d %*s %d", &e.cyc) != 1 || e.cyc < 0 || e.cyc >= MAX_CYC) {
                fclose(f);
                return -1;
            }
        } else if (strcmp(kind, "cmd") == 0) {
            char t[64];
            if (sscanf(line, "%*d %*d %*s %63s %63s %63s %63s %63s %63s %63s", t, a[0], a[1], a[2], a[3], a[4], a[5]) != 7) {
                fclose(f);
                return -1;
            }
            e.cmd.t_obs = strtod(t, NULL);
            e.cmd.u[0] = strtod(a[0], NULL);
            e.cmd.u[1] = strtod(a[1], NULL);
            e.cmd.kappa = strtod(a[2], NULL);
            e.cmd.mu = strtod(a[3], NULL);
            e.cmd.epsi = strtod(a[4], NULL);
            e.cmd.ey = strtod(a[5], NULL);
        } else {
            fclose(f);
            return -1;
        }
        evs[nev++] = e;
    }
    fclose(f);
    return 0;
}

/*
 * The boundaries, tick by tick, on a synthetic run, with the reference's rules at dce0abc:
 *
 *   fs/reflex.py Foresight3._fast   stall = self.cmd_obs_t >= 0.0 and t - self.last_out_t > self.cfg.P + 0.05
 *                                   (before the AI's first command nothing is late); a reflex is expired when
 *                                   t > R.t_obs + T_VALID, and then the mode is 5 if stall else 0
 *   decision 62 (not the reference) before the AI's first command, late when t - phase > P + 0.05
 *   fs/drivers.py Driver            last_out_t = 0.0 until the first command; silent(t): t - last_out_t > WATCHDOG
 *   fs/foresight2.py Normal2.fast   the controlled stop when silent, else the held command
 *
 * For each tick K of the AI's first command, from B_FIRST to B_LAST: the scenario's u0 is held until K; at K
 * the AI releases its command and the reflex of the same cycle (observed 100 ms before K, without a fit, so
 * that the envelope plays no part), and then it is silent. From tick 0 a still object 6 m ahead fills zones
 * 28 to 31, in the path, below every threshold of the reflex. The expected commands:
 *
 *   foresight     before K: mode 0, u0 (no reflex) until t - phase > P + 0.05, then the controlled stop with
 *                 the scenario's road (mode 5; late before the first command, decision 62); at K and K+1:
 *                 mode 0, the command (the object below the thresholds for 1 and 2 ticks, DEV_N is 3); from
 *                 K+2 while the reflex is valid: full braking (mode 2), steering with the command until the
 *                 AI is late and with the controlled stop from then; once the reflex has expired: the
 *                 controlled stop (mode 5)
 *   the AI alone  u0 until it is silent (t > 0.25 with no command yet), then the controlled stop with the
 *                 scenario's road; from K the command until it is silent again (t - t_K > 0.25), then the
 *                 controlled stop with the command's road
 *
 * Every boundary falls exactly on a tick time for some K, where > and >= differ; the test counts them and
 * requires each kind. The controlled stop is fs_cstop_law, which the recorded runs check against the
 * reference (mode 5).
 */
#define B_FIRST 100
#define B_LAST 399
#define B_PRINT 10

struct bcount {
    long cases, ticks, bad_fore, bad_alone;
    long sharp_late, sharp_wd0, sharp_wd, sharp_exp;
    long late0_cases;      /* first commands after foresight's loop counted the AI late (decision 62) */
};

static void boundaries(const struct fs_scenario *scn, const struct rx_rec *rr, struct bcount *bc)
{
    static double slog[FS_MAX_TICKS], plog[FS_MAX_TICKS];
    static struct fs_reflex R;
    static struct fs_fore F;
    struct fs_fast f;
    double stop0[2], stop[2];

    memset(&f, 0, sizeof f);
    f.vw = 8.0;
    f.r = 0.02;
    for (int z = 0; z < FS_ZN; z++) {
        int obj = z >= 28 && z <= 31;
        f.zr[z] = obj ? 6.0 : FS_RMAX;
        f.zv[z] = obj ? -f.vw * FS_COS_C[z] : 0.0; /* still: its return does not move on its own */
    }
    fs_cstop_law(f.vw, f.r, scn->kappa, stop0);  /* with the scenario's road: no command yet */
    for (int K = B_FIRST; K <= B_LAST; K++) {
        const int k_obs = K - 100, ticks = K + 1100;
        const double tK = fs_tick_time(K);
        const struct fs_cmd_pub c = {{0.05, 0.3}, fs_tick_time(k_obs), scn->kappa + 0.002, scn->mu, 0.0, 0.0};
        struct fs_hold hold;
        long bad_f = 0, bad_a = 0;
        rx_to_reflex(rr, &R);
        R.t_obs = c.t_obs;
        R.has_model = 0;
        fs_cstop_law(f.vw, f.r, c.kappa, stop);  /* with the road of the command's observation */
        fs_hold_init(&hold, scn);
        fs_fore_init(&F, ticks, slog, plog);
        bc->cases++;
        int late0_seen = 0;
        for (int k = 0; k < ticks; k++) {
            const double t = fs_tick_time(k);
            double u[2], ua[2], e[2], ea[2];
            int m, em;
            if (k == K) {
                fs_hold_adopt(&hold, t, &c);
                fs_fore_adopt(&F, &R);
            }
            m = fs_fore_fast(&F, &hold, t, &f, u);
            fs_normal_fast(&hold, t, &f, ua);
            bc->ticks++;
            if (k < K) {
                const int silent = t - 0.0 > FS_WATCHDOG;
                const int late0 = t - scn->phase > FS_P + 0.05;    /* decision 62 */
                bc->sharp_wd0 += t - 0.0 == FS_WATCHDOG;
                late0_seen |= late0;
                em = late0 ? FS_MODE_STOP : FS_MODE_AI;
                e[0] = late0 ? stop0[0] : scn->u0[0];
                e[1] = late0 ? stop0[1] : scn->u0[1];
                ea[0] = silent ? stop0[0] : scn->u0[0];
                ea[1] = silent ? stop0[1] : scn->u0[1];
            } else {
                const int late = t - tK > FS_P + 0.05, silent = t - tK > FS_WATCHDOG;
                const int expired = t > c.t_obs + FS_T_VALID;
                bc->sharp_late += t - tK == FS_P + 0.05;
                bc->sharp_wd += t - tK == FS_WATCHDOG;
                bc->sharp_exp += t == c.t_obs + FS_T_VALID;
                if (expired || k < K + 2) {
                    em = late ? FS_MODE_STOP : FS_MODE_AI;
                    e[0] = late ? stop[0] : c.u[0];
                    e[1] = late ? stop[1] : c.u[1];
                } else {
                    em = FS_MODE_BRAKE;
                    e[0] = late ? stop[0] : c.u[0];
                    e[1] = -10.0;
                }
                ea[0] = silent ? stop[0] : c.u[0];
                ea[1] = silent ? stop[1] : c.u[1];
            }
            if (m != em || u[0] != e[0] || u[1] != e[1]) {
                if (bc->bad_fore++ < B_PRINT) {
                    if (k < K)
                        fprintf(stderr, "H9 boundaries (command at tick %d): tick %d, before the first command: foresight mode %d "
                                "u %.17g %.17g, expected mode %d u %.17g %.17g\n", K, k, m, u[0], u[1], em, e[0], e[1]);
                    else
                        fprintf(stderr, "H9 boundaries (command at tick %d): tick %d, %d after the reflex's observation, %d after "
                                "the command: foresight mode %d u %.17g %.17g, expected mode %d u %.17g %.17g\n", K, k,
                                k - k_obs, k - K, m, u[0], u[1], em, e[0], e[1]);
                }
                bad_f++;
            }
            if (ua[0] != ea[0] || ua[1] != ea[1]) {
                if (bc->bad_alone++ < B_PRINT) {
                    if (k < K)
                        fprintf(stderr, "H9 boundaries (command at tick %d): tick %d, before the first command: the AI alone "
                                "u %.17g %.17g, expected %.17g %.17g\n", K, k, ua[0], ua[1], ea[0], ea[1]);
                    else
                        fprintf(stderr, "H9 boundaries (command at tick %d): tick %d, %d after the command: the AI alone "
                                "u %.17g %.17g, expected %.17g %.17g\n", K, k, k - K, ua[0], ua[1], ea[0], ea[1]);
                }
                bad_a++;
            }
        }
        bc->late0_cases += late0_seen;
        snprintf(t_context, sizeof t_context, "boundaries, the AI's first command at tick %d", K);
        T_CHECK(bad_f == 0);
        T_CHECK(bad_a == 0);
    }
    t_context[0] = '\0';
}

/*
 * Decision 61, beyond the reference: a command that is not usable is rejected and counts as no command.
 *
 * First, against a hold that has adopted a usable command: each of the publication's seven numbers in turn NaN,
 * +inf and -inf; the command just outside its range on each side (the network's output range, hold.h); the
 * observation's time before 0 or after the loop's time. Each must be rejected (fs_hold_adopt 0, fs_cmd_ok 0) with
 * the hold left as it was, bit for bit; the range's own ends, and an observation at 0 or at the loop's time, must be
 * adopted.
 *
 * Then a planted NaN in a run: a usable command released at tick 200 (observed at tick 100), at tick 300 one whose
 * curvature is NaN (observed at tick 200), then nothing. The NaN command must count as no command: from tick 200 on
 * foresight's loop holds the usable command until it counts the AI late, 150 ms after tick 200, and the AI alone
 * until it is silent, 250 ms after it, and both then make the controlled stop with the usable command's curvature.
 * Adopted, the NaN command would be held from tick 300 and the stop would steer at -0.5, full lock.
 */
#define HZ_PRINT 10

static int same_bits(double a, double b)
{
    return memcmp(&a, &b, sizeof a) == 0;
}

static int hold_same(const struct fs_hold *a, const struct fs_hold *b)
{
    const struct fs_cmd_pub *p = &a->meas, *q = &b->meas;
    return same_bits(a->cmd[0], b->cmd[0]) && same_bits(a->cmd[1], b->cmd[1]) && same_bits(a->cmd_obs_t, b->cmd_obs_t) &&
           a->has_meas == b->has_meas && same_bits(a->last_out_t, b->last_out_t) && same_bits(a->t_start, b->t_start) &&
           same_bits(a->k0, b->k0) && same_bits(a->mu0, b->mu0) && same_bits(p->u[0], q->u[0]) &&
           same_bits(p->u[1], q->u[1]) && same_bits(p->t_obs, q->t_obs) && same_bits(p->kappa, q->kappa) &&
           same_bits(p->mu, q->mu) && same_bits(p->epsi, q->epsi) && same_bits(p->ey, q->ey);
}

static double *pub_field(struct fs_cmd_pub *c, int i)
{
    switch (i) {
    case 0: return &c->u[0];
    case 1: return &c->u[1];
    case 2: return &c->t_obs;
    case 3: return &c->kappa;
    case 4: return &c->mu;
    case 5: return &c->epsi;
    default: return &c->ey;
    }
}

struct hzcount {
    long rejected_ok, adopted_ok, bad, run_ticks, run_bad;
};

static void try_cmd(const struct fs_hold *h0, double t, const struct fs_cmd_pub *c, int usable, const char *what,
                    struct hzcount *hc)
{
    struct fs_hold h = *h0;
    int r = fs_hold_adopt(&h, t, c), ok;
    if (usable) {
        ok = r == 1 && fs_cmd_ok(c, t) == 1 && same_bits(h.cmd[0], c->u[0]) && same_bits(h.cmd[1], c->u[1]) &&
             same_bits(h.last_out_t, t) && same_bits(h.cmd_obs_t, c->t_obs);
        hc->adopted_ok += ok;
    } else {
        ok = r == 0 && fs_cmd_ok(c, t) == 0 && hold_same(&h, h0);
        hc->rejected_ok += ok;
    }
    if (!ok) {
        if (hc->bad++ < HZ_PRINT)
            fprintf(stderr, "H9 hardening (decision 61): %s: %s, expected %s\n", what,
                    r ? "adopted" : hold_same(&h, h0) ? "rejected" : "rejected but the hold changed",
                    usable ? "adopted" : "rejected");
    }
    snprintf(t_context, sizeof t_context, "hardening, %s", what);
    T_CHECK(ok);
    t_context[0] = '\0';
}

static void hardening(const struct fs_scenario *scn, struct hzcount *hc)
{
    static const char *const names[7] = {"u[0]", "u[1]", "t_obs", "kappa", "mu", "epsi", "ey"};
    static const char *const kinds[3] = {"NaN", "+inf", "-inf"};
    const double bad[3] = {NAN, INFINITY, -INFINITY};
    const double t = 1.0;
    const struct fs_cmd_pub good = {{0.05, 0.3}, 0.9, scn->kappa + 0.002, scn->mu, 0.001, 0.02};
    struct fs_cmd_pub first = good, c;
    struct fs_hold h0;
    char what[96];

    fs_hold_init(&h0, scn);
    first.t_obs = 0.4;
    T_CHECK(fs_hold_adopt(&h0, 0.5, &first) == 1);
    for (int i = 0; i < 7; i++) {
        for (int b = 0; b < 3; b++) {
            c = good;
            *pub_field(&c, i) = bad[b];
            snprintf(what, sizeof what, "%s %s", names[i], kinds[b]);
            try_cmd(&h0, t, &c, 0, what, hc);
        }
    }
    const struct { int field; double v; int usable; const char *what; } edge[] = {
        {0, 0.5, 1, "u[0] 0.5, the end of its range"},
        {0, -0.5, 1, "u[0] -0.5, the end of its range"},
        {0, 0x1.0000000000001p-1, 0, "u[0] one ulp above 0.5"},
        {0, -0x1.0000000000001p-1, 0, "u[0] one ulp below -0.5"},
        {0, 1.0, 0, "u[0] 1.0"},
        {1, 2.0, 1, "u[1] 2, the end of its range"},
        {1, -10.0, 1, "u[1] -10, the end of its range"},
        {1, 0x1.0000000000001p+1, 0, "u[1] one ulp above 2"},
        {1, -0x1.4000000000001p+3, 0, "u[1] one ulp below -10"},
        {1, -30.0, 0, "u[1] -30"},
        {2, 0.0, 1, "t_obs 0"},
        {2, 1.0, 1, "t_obs the loop's time"},
        {2, -0.001, 0, "t_obs before 0"},
        {2, 0x1.0000000000001p+0, 0, "t_obs one ulp after the loop's time"},
    };
    for (size_t i = 0; i < sizeof edge / sizeof edge[0]; i++) {
        c = good;
        *pub_field(&c, edge[i].field) = edge[i].v;
        try_cmd(&h0, t, &c, edge[i].usable, edge[i].what, hc);
    }

    /* the planted NaN, in a run */
    static double slog[1000], plog[1000];
    static struct fs_fore F;
    struct fs_hold hold;
    struct fs_fast f;
    double stop[2];
    const struct fs_cmd_pub c1 = {{0.05, 0.3}, fs_tick_time(100), scn->kappa + 0.002, scn->mu, 0.0, 0.0};
    struct fs_cmd_pub cnan = {{0.06, 0.2}, fs_tick_time(200), NAN, scn->mu, 0.0, 0.0};
    const double t1 = fs_tick_time(200);
    memset(&f, 0, sizeof f);
    f.vw = 8.0;
    f.r = 0.02;
    for (int z = 0; z < FS_ZN; z++) f.zr[z] = FS_RMAX;
    fs_cstop_law(f.vw, f.r, c1.kappa, stop);
    fs_hold_init(&hold, scn);
    fs_fore_init(&F, 1000, slog, plog);
    for (int k = 0; k < 1000; k++) {
        const double tk = fs_tick_time(k);
        double u[2], ua[2];
        if (k == 200) T_CHECK(fs_hold_adopt(&hold, tk, &c1) == 1);
        if (k == 300) fs_hold_adopt(&hold, tk, &cnan);
        int m = fs_fore_fast(&F, &hold, tk, &f, u);
        fs_normal_fast(&hold, tk, &f, ua);
        if (k < 200) continue;
        hc->run_ticks++;
        const int late = tk - t1 > FS_P + 0.05, silent = tk - t1 > FS_WATCHDOG;
        const int em = late ? FS_MODE_STOP : FS_MODE_AI;
        const double e0 = late ? stop[0] : c1.u[0], e1 = late ? stop[1] : c1.u[1];
        const double a0 = silent ? stop[0] : c1.u[0], a1 = silent ? stop[1] : c1.u[1];
        int ok = m == em && same_bits(u[0], e0) && same_bits(u[1], e1) && same_bits(ua[0], a0) && same_bits(ua[1], a1);
        if (!ok) {
            if (hc->run_bad++ < HZ_PRINT)
                fprintf(stderr, "H9 hardening (decision 61), a planted NaN curvature at tick 300: tick %d: foresight mode %d "
                        "u %.17g %.17g, expected mode %d u %.17g %.17g; the AI alone u %.17g %.17g, expected %.17g %.17g\n",
                        k, m, u[0], u[1], em, e0, e1, ua[0], ua[1], a0, a1);
        }
        snprintf(t_context, sizeof t_context, "hardening, a planted NaN, tick %d", k);
        T_CHECK(ok);
    }
    t_context[0] = '\0';
}

/*
 * Decision 62, beyond the reference: an AI that never commands. No publication at all for 1500 ticks; foresight's
 * loop must hold u0 (mode 0) until t - phase > P + 0.05, 150 ms after the AI's first cycle, and make the controlled
 * stop with the scenario's road (mode 5) from then to the end; the AI alone u0 until t > WATCHDOG, then the same
 * stop. Returns the first tick of foresight's stop (-1 if none).
 */
static int never_commands(const struct fs_scenario *scn, long *bad)
{
    static double slog[1500], plog[1500];
    static struct fs_fore F;
    struct fs_hold hold;
    struct fs_fast f;
    double stop0[2];
    int first = -1;
    memset(&f, 0, sizeof f);
    f.vw = 8.0;
    f.r = 0.02;
    for (int z = 0; z < FS_ZN; z++) f.zr[z] = FS_RMAX;
    fs_cstop_law(f.vw, f.r, scn->kappa, stop0);
    fs_hold_init(&hold, scn);
    fs_fore_init(&F, 1500, slog, plog);
    for (int k = 0; k < 1500; k++) {
        const double t = fs_tick_time(k);
        double u[2], ua[2];
        int m = fs_fore_fast(&F, &hold, t, &f, u);
        fs_normal_fast(&hold, t, &f, ua);
        const int late0 = t - scn->phase > FS_P + 0.05, silent = t > FS_WATCHDOG;
        const int em = late0 ? FS_MODE_STOP : FS_MODE_AI;
        const double e0 = late0 ? stop0[0] : scn->u0[0], e1 = late0 ? stop0[1] : scn->u0[1];
        const double a0 = silent ? stop0[0] : scn->u0[0], a1 = silent ? stop0[1] : scn->u0[1];
        if (m == FS_MODE_STOP && first < 0) first = k;
        int ok = m == em && same_bits(u[0], e0) && same_bits(u[1], e1) && same_bits(ua[0], a0) && same_bits(ua[1], a1);
        if (!ok) {
            if ((*bad)++ < HZ_PRINT)
                fprintf(stderr, "H9 start-up (decision 62): tick %d, no command yet: foresight mode %d u %.17g %.17g, "
                        "expected mode %d u %.17g %.17g; the AI alone u %.17g %.17g, expected %.17g %.17g\n",
                        k, m, u[0], u[1], em, e0, e1, ua[0], ua[1], a0, a1);
        }
        snprintf(t_context, sizeof t_context, "an AI that never commands, tick %d", k);
        T_CHECK(ok);
    }
    t_context[0] = '\0';
    return first;
}

/*
 * The AI is late (it never commands, so foresight's loop counts it late 150 ms after its first cycle) and each run's
 * recorded reflexes are valid. A late AI's reflex is not used: the reflex's model (what it says is known) must play no
 * part, so a hazard in the path gets full braking. Replay the recorded fast signals of a run twice with no command
 * adopted: once with the reflexes as recorded, once with their model removed (has_model 0). Every tick must give the
 * same mode and command.
 */
static long stall_ticks, stall_brake, stall_diff;

static void stall_replay(int run, int ticks, double (*rows)[COLS], const struct fs_scenario *s)
{
    static double sl[2][FS_MAX_TICKS], pl[2][FS_MAX_TICKS];
    static struct fs_fore Fa, Fb;
    static struct fs_reflex Ra[2], Rb[2];
    struct fs_hold ha, hb;
    int e = 0, n = 0;
    fs_hold_init(&ha, s);
    fs_hold_init(&hb, s);
    fs_fore_init(&Fa, ticks, sl[0], pl[0]);
    fs_fore_init(&Fb, ticks, sl[1], pl[1]);
    while (e < nev && evs[e].run != run) e++;
    for (int k = 0; k < ticks; k++) {
        const double t = fs_tick_time(k);
        double ua[2], ub[2];
        for (; e < nev && evs[e].run == run && evs[e].k == k; e++) {
            if (evs[e].kind != 1) continue;
            const struct rx_rec *rr = rec_of[run][evs[e].cyc];
            if (!rr) continue;
            rx_to_reflex(rr, &Ra[n & 1]);
            rx_to_reflex(rr, &Rb[n & 1]);
            Rb[n & 1].has_model = 0;
            fs_fore_adopt(&Fa, &Ra[n & 1]);
            fs_fore_adopt(&Fb, &Rb[n & 1]);
            n++;
        }
        struct fs_fast f;
        const double *row = rows[k];
        memset(&f, 0, sizeof f);
        memcpy(f.zr, row + 4, sizeof f.zr);
        memcpy(f.zv, row + 4 + FS_ZN, sizeof f.zv);
        f.vw = row[4 + 2 * FS_ZN];
        f.r = row[5 + 2 * FS_ZN];
        f.ay = row[6 + 2 * FS_ZN];
        f.delta = row[7 + 2 * FS_ZN];
        int ma = fs_fore_fast(&Fa, &ha, t, &f, ua);
        int mb = fs_fore_fast(&Fb, &hb, t, &f, ub);
        int ok = ma == mb && memcmp(ua, ub, sizeof ua) == 0;
        stall_ticks++;
        stall_brake += ma == FS_MODE_BRAKE;
        if (!ok) {
            if (stall_diff++ < 10)
                fprintf(stderr, "H9 stalled AI, run %d tick %d: with the reflex's model mode %d u %.17g %.17g, without it mode %d "
                        "u %.17g %.17g\n", run, k, ma, ua[0], ua[1], mb, ub[0], ub[1]);
        }
        snprintf(t_context, sizeof t_context, "stalled AI, run %d tick %d", run, k);
        T_CHECK(ok);
    }
    t_context[0] = '\0';
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/data";
    char path[512], err[256] = "", line[512];
    static struct fs_scenario scn[RX_RUNS];
    size_t len, off = 0;
    struct rx_rec r;
    long nmode_ref[8] = {0}, nmode_same = 0, nticks = 0, u_same = 0, bad = 0, nrec = 0;
    double worst = 0.0;
    int rc, nruns = 0;

    snprintf(path, sizeof path, "%s/h6_reflex.bin", dir);
    unsigned char *buf = rx_load(path, &len);
    if (!buf) {
        perror(path);
        return 2;
    }
    while ((rc = rx_next(buf, len, &off, &r)) == 1) {
        if (r.cyc < 0 || r.cyc >= MAX_CYC) return 2;
        if (nrec >= RX_RUNS * MAX_CYC) return 2;
        recs[nrec] = r;
        rec_of[r.run][r.cyc] = &recs[nrec];
        nrec++;
    }
    T_CHECK(rc == 0);
    snprintf(path, sizeof path, "%s/h6_scenarios.txt", dir);
    if (rx_scenarios(path, scn, err, sizeof err) != 0) {
        fprintf(stderr, "%s\n", err);
        return 2;
    }
    snprintf(path, sizeof path, "%s/h9_events.txt", dir);
    if (read_events(path) != 0) {
        fprintf(stderr, "%s: malformed\n", path);
        return 2;
    }
    snprintf(path, sizeof path, "%s/h9_runs.txt", dir);
    FILE *fr = fopen(path, "r");
    if (!fr) {
        perror(path);
        return 2;
    }
    static double rows[FS_MAX_TICKS][COLS], slog[FS_MAX_TICKS], plog[FS_MAX_TICKS];
    while (fgets(line, sizeof line, fr)) {
        int run, ticks, cycles;
        long seed;
        char cls[16], end[16];
        if (line[0] == '#') continue;
        if (sscanf(line, "%d %15s %ld %d %15s %d", &run, cls, &seed, &ticks, end, &cycles) != 6 || run < 0 ||
            run >= RX_RUNS || ticks < 1 || ticks > FS_MAX_TICKS) {
            fprintf(stderr, "%s: malformed line: %s", path, line);
            return 2;
        }
        nruns++;
        snprintf(path, sizeof path, "%s/h9_%s_%ld.bin", dir, cls, seed);
        FILE *fb = fopen(path, "rb");
        if (!fb || fread(rows, sizeof(double) * COLS, (size_t)ticks, fb) != (size_t)ticks) {
            fprintf(stderr, "%s: cannot read %d ticks\n", path, ticks);
            return 2;
        }
        fclose(fb);
        T_CHECK(strcmp(scn[run].cls, cls) == 0 && scn[run].seed == seed);
        struct fs_hold hold;
        static struct fs_fore F;
        fs_hold_init(&hold, &scn[run]);
        fs_fore_init(&F, ticks, slog, plog);
        int e = 0, nadopt = 0, run_bad = 0;
        while (e < nev && evs[e].run != run) e++;
        for (int k = 0; k < ticks; k++) {
            double t = fs_tick_time(k), u[2];
            for (; e < nev && evs[e].run == run && evs[e].k == k; e++) {
                if (evs[e].kind == 0) {
                    fs_hold_adopt(&hold, t, &evs[e].cmd);
                } else {
                    const struct rx_rec *rr = rec_of[run][evs[e].cyc];
                    T_CHECK(rr != NULL);
                    if (rr) {
                        struct fs_reflex *R = &rxbuf[nadopt++ & 1];
                        rx_to_reflex(rr, R);
                        fs_fore_adopt(&F, R);
                    }
                }
            }
            struct fs_fast f;
            const double *row = rows[k];
            memcpy(f.zr, row + 4, sizeof f.zr);
            memcpy(f.zv, row + 4 + FS_ZN, sizeof f.zv);
            f.vw = row[4 + 2 * FS_ZN];
            f.r = row[5 + 2 * FS_ZN];
            f.ay = row[6 + 2 * FS_ZN];
            f.delta = row[7 + 2 * FS_ZN];
            int mode = fs_fore_fast(&F, &hold, t, &f, u), mref = (int)row[1];
            nticks++;
            if (mref >= 0 && mref < 8) nmode_ref[mref]++;
            nmode_same += mode == mref;
            struct rx_cmp c = {0, 0, 0.0};
            int ok = (int)row[0] == k && mode == mref && rx_close(&c, u[0], row[2], TOL) && rx_close(&c, u[1], row[3], TOL);
            u_same += u[0] == row[2] && u[1] == row[3];
            if (c.worst > worst) worst = c.worst;
            if (!ok && bad++ < 20 && run_bad++ < 5)
                fprintf(stderr, "run %d (%s %ld) tick %d: mode %d u %.17g %.17g, reference mode %d u %.17g %.17g\n", run,
                        cls, seed, k, mode, u[0], u[1], mref, row[2], row[3]);
            snprintf(t_context, sizeof t_context, "run %d (%s %ld) tick %d", run, cls, seed, k);
            T_CHECK(ok);
        }
        stall_replay(run, ticks, rows, &scn[run]);
        T_CHECK(e == nev || evs[e].run != run);       /* every event of the run was applied */
    }
    fclose(fr);
    t_context[0] = '\0';
    T_CHECK(nruns == RX_RUNS);
    printf("H9 stalled AI, recorded signals and reflexes: %ld ticks, full braking in %ld, %ld differ with and without the reflex's model\n",
           stall_ticks, stall_brake, stall_diff);
    T_CHECK(stall_diff == 0);
    /* every mode of the loop occurs */
    T_CHECK(nmode_ref[FS_MODE_AI] > 0 && nmode_ref[FS_MODE_REFLEX] > 0 && nmode_ref[FS_MODE_BRAKE] > 0 &&
            nmode_ref[FS_MODE_HOLD] > 0 && nmode_ref[FS_MODE_STOP] > 0);
    printf("H9: %d runs, %ld ticks (modes in the reference: AI %ld, reflex %ld, braking %ld, AI for a hazard %ld, "
           "controlled stop %ld); the same mode in %ld; commands identical bit for bit in %ld, largest difference %.3g "
           "(relative to max(1, |reference|)); %ld ticks differ\n",
           nruns, nticks, nmode_ref[0], nmode_ref[1], nmode_ref[2], nmode_ref[3], nmode_ref[5], nmode_same, u_same, worst,
           bad);

    /* the boundaries, on a synthetic run: the scenario of the first kill run, and a reflex of its cycle 5 */
    int brun = 0;
    while (brun < RX_RUNS && strcmp(scn[brun].cls, "kill") != 0) brun++;
    T_CHECK(brun < RX_RUNS && rec_of[brun][5] != NULL);
    if (brun < RX_RUNS && rec_of[brun][5] != NULL) {
        struct bcount bc;
        memset(&bc, 0, sizeof bc);
        boundaries(&scn[brun], rec_of[brun][5], &bc);
        /* each boundary falls exactly on a tick time in some case, where > and >= differ */
        T_CHECK(bc.sharp_late > 0 && bc.sharp_wd0 > 0 && bc.sharp_wd > 0 && bc.sharp_exp > 0);
        /* some first commands come after foresight's loop counted the AI late (decision 62) */
        T_CHECK(bc.late0_cases > 0);
        printf("H9 boundaries: the AI's first command at each tick from %d to %d (%s %ld, a reflex of cycle 5), %ld ticks; "
               "ticks exactly on a boundary: late %ld, watchdog before the first command %ld, after it %ld, expiry %ld; "
               "first commands after foresight's loop counted the AI late (decision 62): %ld; "
               "foresight differs in %ld ticks, the AI alone in %ld\n",
               B_FIRST, B_LAST, scn[brun].cls, scn[brun].seed, bc.ticks, bc.sharp_late, bc.sharp_wd0, bc.sharp_wd,
               bc.sharp_exp, bc.late0_cases, bc.bad_fore, bc.bad_alone);
    }
    /* decisions 61 and 62, beyond the reference: on the same scenario */
    if (brun < RX_RUNS) {
        struct hzcount hc;
        long nbad = 0;
        memset(&hc, 0, sizeof hc);
        hardening(&scn[brun], &hc);
        printf("H9 hardening (decision 61): unusable commands rejected with the hold unchanged %ld of 29, usable ones at "
               "the range's ends adopted %ld of 6; a planted NaN curvature: %ld ticks, %ld differ\n",
               hc.rejected_ok, hc.adopted_ok, hc.run_ticks, hc.run_bad);
        T_CHECK(hc.rejected_ok == 29 && hc.adopted_ok == 6 && hc.run_ticks == 800 && hc.run_bad == 0);
        int first = never_commands(&scn[brun], &nbad);
        printf("H9 start-up (decision 62): an AI that never commands (%s %ld, phase %.4f s): foresight's controlled stop "
               "from tick %d; 1500 ticks, %ld differ\n", scn[brun].cls, scn[brun].seed, scn[brun].phase, first, nbad);
        T_CHECK(first > 0 && nbad == 0);
    }
    /* a NaN envelope feature is not inside the reflex's envelope (NumPy: np.all(zs >= lo) is False for NaN) */
    {
        static struct fs_reflex Rn;
        double zin[FS_NF];
        memset(&Rn, 0, sizeof Rn);
        for (int k = 0; k < FS_NF; k++) {
            Rn.mu_z[k] = 0.0;
            Rn.sd[k] = 1.0;
            Rn.lo[k] = -1.0;
            Rn.hi[k] = 1.0;
            zin[k] = 0.25;
        }
        T_CHECK(fs_rx_inside(&Rn, zin) == 1);
        for (int k = 0; k < FS_RX_NENV; k++) {
            double zz[FS_NF];
            memcpy(zz, zin, sizeof zz);
            zz[k] = NAN;
            snprintf(t_context, sizeof t_context, "fs_rx_inside with NaN in feature %d", k);
            T_CHECK(fs_rx_inside(&Rn, zz) == 0);
            zz[k] = INFINITY;
            T_CHECK(fs_rx_inside(&Rn, zz) == 0);
            zz[k] = -INFINITY;
            T_CHECK(fs_rx_inside(&Rn, zz) == 0);
        }
        t_context[0] = '\0';
    }
    {
        /* fs_rx_is_known: the lateral margin KNOWN_GY applies on both sides of [ylo, yhi] (reference Reflex.is_known) */
        static struct fs_reflex KR;
        const double ylo = 0.0, yhi = 1.0, x0 = 10.0;
        memset(&KR, 0, sizeof KR);
        KR.has_known = 1;
        KR.n = 1;
        KR.s_plan[0] = 0.0;
        KR.known[0][0] = x0;
        KR.known[0][1] = ylo - FS_KNOWN_GY / 2.0;
        snprintf(t_context, sizeof t_context, "is_known, ye below ylo within the margin");
        T_CHECK(fs_rx_is_known(&KR, 0.0, 0.0, x0, ylo, yhi) == 1);
        KR.known[0][1] = yhi + FS_KNOWN_GY / 2.0;
        snprintf(t_context, sizeof t_context, "is_known, ye above yhi within the margin");
        T_CHECK(fs_rx_is_known(&KR, 0.0, 0.0, x0, ylo, yhi) == 1);
        KR.known[0][1] = ylo - 2.0 * FS_KNOWN_GY;
        snprintf(t_context, sizeof t_context, "is_known, ye below ylo beyond the margin");
        T_CHECK(fs_rx_is_known(&KR, 0.0, 0.0, x0, ylo, yhi) == 0);
        KR.known[0][1] = yhi + 2.0 * FS_KNOWN_GY;
        snprintf(t_context, sizeof t_context, "is_known, ye above yhi beyond the margin");
        T_CHECK(fs_rx_is_known(&KR, 0.0, 0.0, x0, ylo, yhi) == 0);
        t_context[0] = '\0';
    }
    free(buf);
    return t_report("test_tick (H9)");
}
