/*
 * H4 (PLAN.md 9.1): the world and its sensors against the reference, over the five recorded runs of
 * build/data (tools/record_inputs.py world): child 3000013 and object 3010001 with brake-ttc-hand, slip
 * 3020000, gust 3030000 and kill 3050000 with the AI alone.
 *
 * Each run's applied commands (every tick) are replayed through the C world, which senses, steps and
 * checks as the reference's did. Every 5th tick and the last, what it returns is compared with what the
 * reference's returned: the state, the observation, the measured lateral acceleration and s, the track's
 * id and birth, the 60 zones' ranges and radial velocities and the four other fast signals. Numbers
 * within 1e-12 (relative to the larger of 1 and the reference's magnitude); every discrete value equal:
 * the tick, the track's id and birth time, how and when the run ended, when the main object was first
 * detected and first seen in a zone, and when a patch or gust began.
 *
 *   test_world [build/data]
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scenario.h"
#include "test.h"
#include "world.h"

#define SCOLS (1 + NX + NOBS + 4 + 2 * FS_ZN + 4)

static double worst_rel;
static long n_vals, n_same;

static double rd(const char *tok, int *none)
{
    *none = strcmp(tok, "none") == 0;
    return *none ? 0.0 : strtod(tok, NULL);
}

static int near(double ours, double ref)
{
    double scale = fabs(ref) > 1.0 ? fabs(ref) : 1.0;
    n_vals++;
    if (ours == ref) {
        n_same++;
        return 1;
    }
    if (fabs(ours - ref) / scale > worst_rel) worst_rel = fabs(ours - ref) / scale;
    return fabs(ours - ref) <= 1e-12 * scale;
}

/* an optional time: present in both and equal, or absent in both */
static int same_opt(int has, double v, int ref_none, double ref)
{
    return ref_none ? !has : (has && v == ref);
}

static const char *col_name(int c, char *buf, size_t n)
{
    static const char *const x[] = {"s", "ey", "epsi", "vx", "vy", "r", "delta", "a"};
    static const char *const o[] = {"v", "vy", "r", "ey", "epsi", "delta", "a", "kappa", "mu", "vref",
                                    "ped", "pdx", "py", "pvx", "pvy", "ypark", "odx", "ov"};
    static const char *const m[] = {"ay_meas", "s", "ped_id", "ped_tdet"};
    static const char *const f[] = {"vw", "r", "ay", "delta"};
    if (c == 0) snprintf(buf, n, "k");
    else if (c < 1 + NX) snprintf(buf, n, "x.%s", x[c - 1]);
    else if (c < 1 + NX + NOBS) snprintf(buf, n, "obs.%s", o[c - 1 - NX]);
    else if (c < 1 + NX + NOBS + 4) snprintf(buf, n, "%s", m[c - 1 - NX - NOBS]);
    else if (c < 1 + NX + NOBS + 4 + FS_ZN) snprintf(buf, n, "zr[%d]", c - 1 - NX - NOBS - 4);
    else if (c < 1 + NX + NOBS + 4 + 2 * FS_ZN) snprintf(buf, n, "zv[%d]", c - 1 - NX - NOBS - 4 - FS_ZN);
    else snprintf(buf, n, "fast.%s", f[c - 1 - NX - NOBS - 4 - 2 * FS_ZN]);
    return buf;
}

static void ours_row(const struct fs_world *w, const struct fs_meas *m, int k, double row[SCOLS])
{
    int c = 0;
    row[c++] = k;
    for (int i = 0; i < NX; i++) row[c++] = w->x[i];
    for (int i = 0; i < NOBS; i++) row[c++] = m->obs[i];
    row[c++] = m->ay;
    row[c++] = m->s;
    row[c++] = m->ped_id;
    row[c++] = m->ped_id >= 0 ? m->ped_tdet : -1.0;
    for (int i = 0; i < FS_ZN; i++) row[c++] = m->fast.zr[i];
    for (int i = 0; i < FS_ZN; i++) row[c++] = m->fast.zv[i];
    row[c++] = m->fast.vw;
    row[c++] = m->fast.r;
    row[c++] = m->fast.ay;
    row[c++] = m->fast.delta;
}

static void one_run(const char *dir, char *line)
{
    char *tok[64], err[256], path[512], name[32];
    int nt = 0, none;
    struct fs_scenario *scn = malloc(sizeof *scn);
    struct fs_world *w = malloc(sizeof *w);
    struct fs_meas m;
    for (char *p = strtok(line, " \n"); p && nt < 64; p = strtok(NULL, " \n")) tok[nt++] = p;
    if (nt != 24 || !scn || !w) {
        T_CHECK(!"a run line of h4_world.txt has 24 fields");
        free(scn);
        free(w);
        return;
    }
    const char *cls = tok[1];
    long seed = atol(tok[2]);
    int ticks = atoi(tok[4]), ns = atoi(tok[5]);
    snprintf(path, sizeof path, "%s/h4_scenarios.txt", dir);
    snprintf(t_context, sizeof t_context, "%s %ld: the scenario and the recorded run", cls, seed);
    err[0] = '\0';
    int loaded = fs_scenario_find(path, cls, seed, scn, err, sizeof err) == 1;
    snprintf(path, sizeof path, "%s/h4_%s_%ld.bin", dir, cls, seed);
    FILE *f = fopen(path, "rb");
    double *U = malloc(sizeof(double) * 2 * (size_t)ticks), *S = malloc(sizeof(double) * SCOLS * (size_t)ns);
    loaded = loaded && f && U && S && fread(U, sizeof(double) * 2, (size_t)ticks, f) == (size_t)ticks &&
             fread(S, sizeof(double) * SCOLS, (size_t)ns, f) == (size_t)ns;
    if (f) fclose(f);
    T_CHECK(loaded);
    if (!loaded) {
        fprintf(stderr, "%s %ld: %s\n", cls, seed, err[0] ? err : "cannot read the recorded run");
        free(U), free(S), free(scn), free(w);
        return;
    }

    fs_world_init(w, scn);
    int k = 0, si = 0, bad_samples = 0;
    for (k = 0; k < ticks; k++) {
        fs_world_sense(w, &m);
        if (si < ns && (int)S[(size_t)si * SCOLS] == k) {
            double row[SCOLS];
            const double *ref = S + (size_t)si * SCOLS;
            int bad = 0;
            ours_row(w, &m, k, row);
            for (int c = 0; c < SCOLS; c++) {
                int discrete = c == 0 || c == 1 + NX + NOBS + 2 || c == 1 + NX + NOBS + 3;
                int ok = discrete ? row[c] == ref[c] : near(row[c], ref[c]);
                if (!ok && !bad) {
                    snprintf(t_context, sizeof t_context, "%s %ld, tick %d, %s: %.17g, reference %.17g (first "
                             "value that differs in this sample)", cls, seed, k, col_name(c, name, sizeof name),
                             row[c], ref[c]);
                }
                if (!ok) bad = 1;
            }
            /* one check per sample: every value within 1e-12, every discrete value equal */
            T_CHECK(!bad);
            bad_samples += bad;
            si++;
        }
        fs_world_step(w, U + 2 * k);
        if (w->end) break;
    }
    int n = k < ticks ? k + 1 : ticks;
    snprintf(t_context, sizeof t_context, "%s %ld: %d samples differ; %d ticks (reference %d), %d samples read of %d",
             cls, seed, bad_samples, n, ticks, si, ns);
    T_CHECK(bad_samples == 0);
    T_CHECK(n == ticks && si == ns);

    /* the outcome: end kind t_end impact world_t t_det t_zone t_onset min_clear max_ey max_beta x[8] */
    double t_end = w->end ? w->end_t : (double)n * 0.001, impact = w->end ? w->end_impact : 0.0;
    snprintf(t_context, sizeof t_context, "%s %ld: end %s (reference %s), t_end %.17g (reference %s)", cls, seed,
             FS_END_NAMES[w->end], tok[6], t_end, tok[7]);
    T_CHECK(strcmp(FS_END_NAMES[w->end], tok[6]) == 0);
    T_CHECK(t_end == rd(tok[7], &none));
    T_CHECK(near(impact, rd(tok[8], &none)));
    T_CHECK(w->t == rd(tok[9], &none));
    double v = rd(tok[10], &none);
    T_CHECK(same_opt(w->has_t_det, w->t_det, none, v));
    v = rd(tok[11], &none);
    T_CHECK(same_opt(w->has_t_zone, w->t_zone, none, v));
    v = rd(tok[12], &none);
    T_CHECK(same_opt(w->has_t_onset, w->t_onset, none, v));
    snprintf(t_context, sizeof t_context, "%s %ld: min_clear %.17g, max_ey %.17g, max_beta %.17g", cls, seed,
             w->min_clear, w->max_ey, w->max_beta);
    T_CHECK(near(w->min_clear, rd(tok[13], &none)));
    T_CHECK(near(w->max_ey, rd(tok[14], &none)));
    T_CHECK(near(w->max_beta, rd(tok[15], &none)));
    for (int i = 0; i < NX; i++) T_CHECK(near(w->x[i], rd(tok[16 + i], &none)));
    printf("H4 %s %ld: %d ticks, %d samples, end %s\n", cls, seed, n, si, FS_END_NAMES[w->end]);
    free(U), free(S), free(scn), free(w);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/data";
    char path[512], line[4096];
    int runs = 0;
    snprintf(path, sizeof path, "%s/h4_world.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) {
        perror(path);
        fprintf(stderr, "make the reference data first: tools/record_inputs.py world\n");
        return 2;
    }
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "run ", 4) != 0) continue;
        one_run(dir, line);
        runs++;
    }
    fclose(f);
    t_context[0] = '\0';
    T_CHECK(runs == 5);
    printf("H4: %d runs; %ld values compared, %ld identical to the reference bit for bit; largest relative "
           "difference %.3g\n", runs, n_vals, n_same, worst_rel);
    return t_report("test_world (H4)");
}
