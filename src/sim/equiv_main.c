/*
 * fs_equiv: equivalence E2 (PLAN.md 6.2 to 6.4) on the host: the C closed loop against the reference's
 * recorded outcomes (tests/data/reference-equiv.txt, from RESULTS-3's run) for the scenarios of
 * tests/data/scenarios-equiv.txt.
 *
 * What counts as the same outcome (PLAN.md 6.4, fixed before any result): the same end (ok, or the same
 * kind of failure); the run ends in the same tick, or both run to the scenario's end; for a collision,
 * impact speeds within 0.01 m/s; in class benign, the same phantom-braking verdicts at -5 and at
 * -3 m/s^2 (20 ms or more). Also printed, though they do not decide: the longest hard braking at -5 and
 * -3 m/s^2, a brake rule's first trigger, and the final speed.
 *
 *   fs_equiv SCENARIOS REFERENCE [--vehicles normal,brake-lane,...] [--part i/n]
 *            [--ticks DIR] [--mode-ticks FILE] [--info FILE]
 *   fs_equiv SCENARIOS REFERENCE --outcomes FILE
 *
 * One line per run: "run cls seed vehicle same|DIFF ...", with the run's digest (run.h); --part i/n takes
 * every n-th scenario from the i-th (scripts/equiv_host.sh runs the parts in parallel and sums them up).
 * With --outcomes, the runs are not made here: FILE holds outcomes computed elsewhere (fs_sim's lines,
 * E3), which are compared in the same way.
 *
 * --info FILE, with --ticks DIR or --mode-ticks FILE or both: PLAN.md 6.4's items that are reported and decide
 * nothing. DIR (build/data, from tools/record_traces.py) holds the runs whose ticks the reference recorded:
 * h4_world.txt's runs, each with h4_<cls>_<seed>.bin, the command applied at every tick; h9_runs.txt's foresight
 * runs, each with h9_<cls>_<seed>.bin, the loop's mode and command at every tick, and h9_events.txt, what was
 * released to the loop. FILE given to --mode-ticks (tests/data/reference-mode-ticks.txt, from
 * tools/export_mode_ticks.py) holds, for each scenario, the reference's ticks in each mode of foresight's loop.
 * The --info FILE gets one line per run line, in the same order:
 *   info cls seed vehicle record=none                 the reference did not record this run tick by tick
 *   info cls seed foresight record=none mode_ticks=c0,...,c5/r0,...,r5 modes=differ(counts)|unknown(equal_counts)
 *                                                      nor this one, but its ticks in modes 0 to 5 (the C run's and
 *                                                      the reference's) are known: when they differ, the sequences
 *                                                      of modes are not identical; when they are equal, whether
 *                                                      they are is not known
 *   info cls seed vehicle record=F unread=WHY          its record F (or memory for it) could not be had: nothing
 *                                                      compared
 *   info cls seed vehicle record=F|none run=NOREF|ERROR  no run made (no reference outcome), or the run failed
 *   info cls seed vehicle record=F ticks=C/R cmd_first_diff=K max_diff=D commands_fnv=X/Y modes=M [reflexes=A/B]
 * C and R: the ticks of the C run and of the record. K: the first tick at which the commands differ by more
 * than 1e-6 (rad or m/s^2; NaN counts as a difference) among the ticks both ran, or "none", or "K(end)" when
 * none does there but one run has ticks the other has not. D: the largest difference over those ticks (NaN
 * printed as nan). X/Y: FNV-1a of the C run's commands and of the record's (the same bits: the same value).
 * M, foresight only (else n/a): "identical", "differ@K:c/r" (the first tick at which the modes differ, the C
 * run's and the record's mode there) or "differ@K(end)". A/B, foresight only: the reflexes adopted by the C
 * run and released to the reference's loop. The run lines on standard output and the exit status are the same
 * with or without: when the records or the counts cannot be read, or FILE opened, no information is written,
 * and a write error on FILE is only reported (standard error, both).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "digest.h"
#include "run.h"
#include "scenario.h"

#define MAX_SCN 400

struct ref {
    char cls[16], end[16];
    long seed;
    int veh, hard, b3, has_trig;
    double t_end, impact, trig, v_end;
};

static double hx(const char *s, int *has)
{
    if (strcmp(s, "none") == 0) {
        if (has) *has = 0;
        return 0.0;
    }
    if (has) *has = 1;
    return strtod(s, NULL);
}

static const struct ref *find(const struct ref *refs, int nref, const char *cls, long seed, int v)
{
    for (int j = 0; j < nref; j++)
        if (refs[j].veh == v && refs[j].seed == seed && strcmp(refs[j].cls, cls) == 0) return &refs[j];
    return NULL;
}

/* PLAN.md 6.4: one line per run, "same" or "DIFF" and the details */
static void report(const char *cls, long seed, int v, const struct fs_outcome *o, const struct ref *x)
{
    if (!x) {
        printf("run %s %ld %s NOREF\n", cls, seed, FS_VEHICLE_NAMES[v]);
        return;
    }
    const char *end = FS_END_NAMES[o->end];
    int same_end = strcmp(end, x->end) == 0;
    int same_tick = o->t_end == x->t_end;
    int same_impact = o->end == FS_END_NONE || (o->impact - x->impact <= 0.01 && x->impact - o->impact <= 0.01);
    int benign = strcmp(cls, "benign") == 0;
    int same_ph = !benign || ((o->hard_ms >= 20) == (x->hard >= 20) && (o->brake3_ms >= 20) == (x->b3 >= 20));
    int same = same_end && same_tick && same_impact && same_ph;
    printf("run %s %ld %s %s end=%s/%s t_end=%.6f/%.6f impact=%.4f/%.4f hard=%d/%d b3=%d/%d trig=", cls, seed,
           FS_VEHICLE_NAMES[v], same ? "same" : "DIFF", end, x->end, o->t_end, x->t_end, o->impact, x->impact,
           o->hard_ms, x->hard, o->brake3_ms, x->b3);
    if (o->has_trig) printf("%.3f", o->trig); else printf("none");
    printf("/");
    if (x->has_trig) printf("%.3f", x->trig); else printf("none");
    printf(" v_end=%.6f/%.6f digest=%016llx%s%s%s%s", o->v_end, x->v_end, (unsigned long long)o->digest,
           same_end ? "" : " [end]", same_tick ? "" : " [tick]", same_impact ? "" : " [impact]",
           same_ph ? "" : " [phantom]");
    /* reported, not deciding (PLAN.md 6.4): foresight's ticks by mode and its reflexes adopted */
    if (v == FS_VEH_FORESIGHT && o->nreflex > 0)
        printf(" modes=%ld/%ld/%ld/%ld/%ld reflexes=%d/%d", o->modes[0], o->modes[1], o->modes[2], o->modes[3], o->modes[5],
               o->nreflex, o->nmodel);
#ifdef FS_TEST_ALL_ROWS
    /* the test build of decision 60 (scripts/equiv_allrows.sh): the rows of foresight's reflexes */
    if (v == FS_VEH_FORESIGHT && o->nreflex > 0) printf(" rows=%d-%d", o->rows_min, o->rows_max);
#endif
    printf("\n");
    fflush(stdout);
}

/* ---------------------------------------------- PLAN.md 6.4's reported items (--ticks, --info): no decision */

#define MAX_TREC 64
#define TICK_TOL 1e-6
#define H4_COLS 155L                 /* the sensors' sample rows after the commands (record_traces.py) */
#define H9_COLS 128L                 /* k mode u0 u1 zr[60] zv[60] vw r ay delta */

/* a run the reference recorded tick by tick */
struct trec {
    char cls[16], file[64];
    long seed;
    int veh, n, ns, kind, idx, nreflex;   /* kind 4: h4 (commands), 9: h9 (mode and command); idx: h9's run */
};

static struct trec trecs[MAX_TREC];
static int ntrec;

static int ticks_index(const char *dir)
{
    char path[1024], line[4096], cls[16], drv[32], kind[16];
    long seed;
    int n, ns, idx, k;
    FILE *f;

    snprintf(path, sizeof path, "%s/h4_world.txt", dir);
    if (!(f = fopen(path, "r"))) goto fail;
    while (fgets(line, sizeof line, f) && ntrec < MAX_TREC) {
        struct trec *t = &trecs[ntrec];
        if (sscanf(line, "run %15s %ld %31s %d %d", cls, &seed, drv, &n, &ns) != 5 || fs_vehicle_index(drv) < 0 ||
            n < 1 || n > FS_MAX_TICKS || ns < 0)
            continue;
        memset(t, 0, sizeof *t);
        snprintf(t->cls, sizeof t->cls, "%s", cls);
        snprintf(t->file, sizeof t->file, "h4_%s_%ld.bin", cls, seed);
        t->seed = seed;
        t->veh = fs_vehicle_index(drv);
        t->n = n;
        t->ns = ns;
        t->kind = 4;
        ntrec++;
    }
    fclose(f);
    snprintf(path, sizeof path, "%s/h9_runs.txt", dir);
    if (!(f = fopen(path, "r"))) goto fail;
    while (fgets(line, sizeof line, f) && ntrec < MAX_TREC) {
        struct trec *t = &trecs[ntrec];
        if (line[0] == '#' || sscanf(line, "%d %15s %ld %d", &idx, cls, &seed, &n) != 4 || n < 1 || n > FS_MAX_TICKS)
            continue;
        memset(t, 0, sizeof *t);
        snprintf(t->cls, sizeof t->cls, "%s", cls);
        snprintf(t->file, sizeof t->file, "h9_%s_%ld.bin", cls, seed);
        t->seed = seed;
        t->veh = FS_VEH_FORESIGHT;
        t->n = n;
        t->kind = 9;
        t->idx = idx;
        ntrec++;
    }
    fclose(f);
    snprintf(path, sizeof path, "%s/h9_events.txt", dir);
    if (!(f = fopen(path, "r"))) goto fail;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || sscanf(line, "%d %d %15s", &idx, &k, kind) != 3 || strcmp(kind, "reflex") != 0) continue;
        for (int j = 0; j < ntrec; j++)
            if (trecs[j].kind == 9 && trecs[j].idx == idx) trecs[j].nreflex++;
    }
    fclose(f);
    return 0;
fail:
    perror(path);
    return -1;
}

static const struct trec *ticks_find(const char *cls, long seed, int v)
{
    for (int j = 0; j < ntrec; j++)
        if (trecs[j].veh == v && trecs[j].seed == seed && strcmp(trecs[j].cls, cls) == 0) return &trecs[j];
    return NULL;
}

/* the record's commands (n rows) and, for h9, its modes; NULL and *why on failure */
static double (*ticks_read(const char *dir, const struct trec *t, double **modes, const char **why))[2]
{
    char path[1024];
    double (*u)[2] = malloc(sizeof *u * (size_t)t->n), row[H9_COLS];
    double *md = t->kind == 9 ? malloc(sizeof *md * (size_t)t->n) : NULL;
    long want = t->kind == 4 ? (2L * t->n + H4_COLS * t->ns) * 8L : H9_COLS * t->n * 8L;
    FILE *f = NULL;

    *why = "memory";
    if (!u || (t->kind == 9 && !md)) goto fail;
    snprintf(path, sizeof path, "%s/%s", dir, t->file);
    *why = "missing";
    if (!(f = fopen(path, "rb"))) goto fail;
    *why = "size";
    if (fseek(f, 0, SEEK_END) != 0 || ftell(f) != want || fseek(f, 0, SEEK_SET) != 0) goto fail;
    if (t->kind == 4) {
        *why = "short";
        if (fread(u, sizeof *u, (size_t)t->n, f) != (size_t)t->n) goto fail;
    } else {
        for (int k = 0; k < t->n; k++) {
            *why = "short";
            if (fread(row, sizeof row[0], (size_t)H9_COLS, f) != (size_t)H9_COLS) goto fail;
            *why = "tick";
            if (row[0] != (double)k) goto fail;
            md[k] = row[1];
            u[k][0] = row[2];
            u[k][1] = row[3];
        }
    }
    fclose(f);
    *modes = md;
    return u;
fail:
    if (f) fclose(f);
    free(u);
    free(md);
    return NULL;
}

/* the reference's ticks in each mode of foresight's loop, by scenario (--mode-ticks) */
struct mtick {
    char cls[16];
    long seed, m[6];
};

static struct mtick mticks[MAX_SCN];
static int nmtick;

static int mode_ticks_read(const char *path)
{
    char line[1024], cls[16], more[2];
    long seed, m[6];
    FILE *f = fopen(path, "r");

    if (!f) {
        perror(path);
        return -1;
    }
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (nmtick >= MAX_SCN ||
            sscanf(line, "%15s %ld %ld %ld %ld %ld %ld %ld %1s", cls, &seed, &m[0], &m[1], &m[2], &m[3], &m[4], &m[5],
                   more) != 8 ||
            m[0] < 0 || m[1] < 0 || m[2] < 0 || m[3] < 0 || m[4] < 0 || m[5] < 0) {
            fprintf(stderr, "%s: not a line \"cls seed t0 t1 t2 t3 t4 t5\" (or more than %d): %s", path, MAX_SCN, line);
            fclose(f);
            return -1;
        }
        snprintf(mticks[nmtick].cls, sizeof mticks[nmtick].cls, "%s", cls);
        mticks[nmtick].seed = seed;
        memcpy(mticks[nmtick].m, m, sizeof m);
        nmtick++;
    }
    fclose(f);
    return 0;
}

static const struct mtick *mode_ticks_find(const char *cls, long seed)
{
    for (int j = 0; j < nmtick; j++)
        if (mticks[j].seed == seed && strcmp(mticks[j].cls, cls) == 0) return &mticks[j];
    return NULL;
}

/* the information line of one run (the format is in the comment at the top); norun, if not NULL, ends the
   line instead of the comparison ("run=NOREF", "run=ERROR", "unread=memory") */
static void ticks_info(FILE *info, const char *dir, const char *cls, long seed, int v, const struct trec *t,
                       const char *norun, const struct fs_outcome *o, double (*us)[2], const unsigned char *modes)
{
    fprintf(info, "info %s %ld %s record=%s", cls, seed, FS_VEHICLE_NAMES[v], t ? t->file : "none");
    if (norun) {
        fprintf(info, " %s\n", norun);
        return;
    }
    if (!t) {
        /* foresight without a per-tick record: its ticks by mode, the C run's and the reference's */
        const struct mtick *r = v == FS_VEH_FORESIGHT && o ? mode_ticks_find(cls, seed) : NULL;
        if (r) {
            int same = 1;
            fprintf(info, " mode_ticks=");
            for (int j = 0; j < 6; j++) {
                fprintf(info, "%s%ld", j ? "," : "", o->modes[j]);
                if (o->modes[j] != r->m[j]) same = 0;
            }
            for (int j = 0; j < 6; j++) fprintf(info, "%s%ld", j ? "," : "/", r->m[j]);
            fprintf(info, " modes=%s", same ? "unknown(equal_counts)" : "differ(counts)");
        }
        fprintf(info, "\n");
        return;
    }
    const char *why;
    double *rmode = NULL;
    double (*ru)[2] = ticks_read(dir, t, &rmode, &why);
    if (!ru) {
        fprintf(info, " unread=%s\n", why);
        return;
    }
    int nc = o->n, nr = t->n, common = nc < nr ? nc : nr, first = -1, nan = 0, mfirst = -1;
    double mx = 0.0;
    for (int k = 0; k < common; k++) {
        for (int j = 0; j < 2; j++) {
            double d = fabs(us[k][j] - ru[k][j]);
            if (d != d) nan = 1;
            else if (d > mx) mx = d;
            if (first < 0 && !(d <= TICK_TOL)) first = k;
        }
        if (rmode && mfirst < 0 && (double)modes[k] != rmode[k]) mfirst = k;
    }
    fprintf(info, " ticks=%d/%d cmd_first_diff=", nc, nr);
    if (first >= 0) fprintf(info, "%d", first);
    else if (nc != nr) fprintf(info, "%d(end)", common);
    else fprintf(info, "none");
    if (nan) fprintf(info, " max_diff=nan");
    else fprintf(info, " max_diff=%.3g", mx);
    fprintf(info, " commands_fnv=%016llx/%016llx", (unsigned long long)fs_digest64(us, sizeof *us * (size_t)nc),
            (unsigned long long)fs_digest64(ru, sizeof *ru * (size_t)nr));
    if (!rmode) fprintf(info, " modes=n/a");
    else if (mfirst >= 0) fprintf(info, " modes=differ@%d:%d/%g", mfirst, modes[mfirst], rmode[mfirst]);
    else if (nc != nr) fprintf(info, " modes=differ@%d(end)", common);
    else fprintf(info, " modes=identical");
    if (rmode) fprintf(info, " reflexes=%d/%d", o->nreflex, t->nreflex);
    fprintf(info, "\n");
    free(ru);
    free(rmode);
}

int main(int argc, char **argv)
{
    static struct fs_scenario scn[MAX_SCN];
    static struct ref refs[MAX_SCN * FS_NVEH];
    int want[FS_NVEH] = {1, 1, 1, 1}, part = 0, nparts = 1, nscn = 0, nref = 0, r;
    const char *outcomes = NULL, *ticks = NULL, *mode_ticks = NULL, *info_path = NULL;
    FILE *info = NULL;
    char err[256], line[1024];

    if (argc < 3) {
        fprintf(stderr, "usage: fs_equiv SCENARIOS REFERENCE [--vehicles a,b,...] [--part i/n] [--ticks DIR] "
                        "[--mode-ticks FILE] [--info FILE]\n"
                        "       fs_equiv SCENARIOS REFERENCE --outcomes FILE\n");
        return 2;
    }
    for (int a = 3; a < argc; a++) {
        if (strcmp(argv[a], "--vehicles") == 0 && a + 1 < argc) {
            char buf[256], *tok;
            memset(want, 0, sizeof want);
            snprintf(buf, sizeof buf, "%s", argv[++a]);
            for (tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
                int v = fs_vehicle_index(tok);
                if (v < 0) {
                    fprintf(stderr, "unknown vehicle %s\n", tok);
                    return 2;
                }
                want[v] = 1;
            }
        } else if (strcmp(argv[a], "--outcomes") == 0 && a + 1 < argc) {
            outcomes = argv[++a];
        } else if (strcmp(argv[a], "--ticks") == 0 && a + 1 < argc) {
            ticks = argv[++a];
        } else if (strcmp(argv[a], "--mode-ticks") == 0 && a + 1 < argc) {
            mode_ticks = argv[++a];
        } else if (strcmp(argv[a], "--info") == 0 && a + 1 < argc) {
            info_path = argv[++a];
        } else if (strcmp(argv[a], "--part") == 0 && a + 1 < argc) {
            if (sscanf(argv[++a], "%d/%d", &part, &nparts) != 2 || nparts < 1 || part < 0 || part >= nparts) {
                fprintf(stderr, "bad --part\n");
                return 2;
            }
        } else {
            fprintf(stderr, "unknown argument %s\n", argv[a]);
            return 2;
        }
    }
    /* the per-tick records and the ticks by mode are compared only with the runs made here (fs_sim's lines
       hold neither) */
    if (!(ticks || mode_ticks) != !info_path || (info_path && outcomes)) {
        fprintf(stderr, "--info goes with --ticks or --mode-ticks or both, and not with --outcomes\n");
        return 2;
    }
    /* the information decides nothing: what cannot be read or opened for it leaves it out, the runs are made
       and reported as always */
    if (info_path) {
        const char *bad = NULL;
        if (ticks && ticks_index(ticks) != 0) bad = ticks;
        else if (mode_ticks && mode_ticks_read(mode_ticks) != 0) bad = mode_ticks;
        else if (!(info = fopen(info_path, "w"))) {
            perror(info_path);
            bad = info_path;
        }
        if (bad) {
            fprintf(stderr, "fs_equiv: %s: no information written to %s (PLAN.md 6.4's reported items, which decide "
                            "nothing)\n", bad, info_path);
            ntrec = 0;
            nmtick = 0;
        }
    }
    FILE *f = fopen(argv[1], "r");
    if (!f) {
        perror(argv[1]);
        return 2;
    }
    while (nscn < MAX_SCN && (r = fs_scenario_read(f, &scn[nscn], err, sizeof err)) == 1) nscn++;
    fclose(f);
    if (r < 0) {
        fprintf(stderr, "%s: %s\n", argv[1], err);
        return 2;
    }
    f = fopen(argv[2], "r");
    if (!f) {
        perror(argv[2]);
        return 2;
    }
    while (fgets(line, sizeof line, f) && nref < MAX_SCN * FS_NVEH) {
        char veh[32], te[64], im[64], tr[64], ve[64];
        struct ref *x = &refs[nref];
        if (line[0] == '#') continue;
        if (sscanf(line, "%15s %ld %31s %15s %63s %63s %d %d %63s %63s", x->cls, &x->seed, veh, x->end, te, im, &x->hard,
                   &x->b3, tr, ve) != 10)
            continue;
        x->veh = fs_vehicle_index(veh);
        x->t_end = hx(te, NULL);
        x->impact = hx(im, NULL);
        x->trig = hx(tr, &x->has_trig);
        x->v_end = hx(ve, NULL);
        nref++;
    }
    fclose(f);

    if (outcomes) {
        /* outcomes computed elsewhere (fs_sim on QNX): one line each, in the reference file's format plus a
           digest */
        f = fopen(outcomes, "r");
        if (!f) {
            perror(outcomes);
            return 2;
        }
        while (fgets(line, sizeof line, f)) {
            char cls[16], veh[32], end[16], te[64], im[64], tr[64], ve[64];
            unsigned long long dg;
            long seed;
            struct fs_outcome o;
            memset(&o, 0, sizeof o);
            if (line[0] == '#') continue;
            if (sscanf(line, "%15s %ld %31s %15s %63s %63s %d %d %63s %63s %llx", cls, &seed, veh, end, te, im, &o.hard_ms,
                       &o.brake3_ms, tr, ve, &dg) != 11) {
                fprintf(stderr, "bad outcome line: %s", line);
                return 2;
            }
            int v = fs_vehicle_index(veh);
            o.end = -1;
            for (int e = 0; e < 6; e++)
                if (strcmp(end, FS_END_NAMES[e]) == 0) o.end = e;
            if (v < 0 || o.end < 0) {
                fprintf(stderr, "bad outcome line: %s", line);
                return 2;
            }
            o.t_end = hx(te, NULL);
            o.impact = hx(im, NULL);
            o.trig = hx(tr, &o.has_trig);
            o.v_end = hx(ve, NULL);
            o.digest = dg;
            report(cls, seed, v, &o, find(refs, nref, cls, seed, v));
        }
        fclose(f);
        return 0;
    }
    for (int i = part; i < nscn; i += nparts) {
        const struct fs_scenario *s = &scn[i];
        for (int v = 0; v < FS_NVEH; v++) {
            if (!want[v]) continue;
            const struct ref *x = find(refs, nref, s->cls, s->seed, v);
            struct fs_outcome o;
            /* a run the reference recorded tick by tick keeps its commands and modes (fs_run_modes: the same
               run, its arrays kept); without them it is not compared, and the run is made as always */
            const struct trec *t = info ? ticks_find(s->cls, s->seed, v) : NULL;
            double (*us)[2] = t && x ? malloc(sizeof *us * (size_t)s->n_ticks) : NULL;
            unsigned char *md = t && x ? malloc((size_t)s->n_ticks) : NULL;
            int keep = us && md;
            if (x && (keep ? fs_run_modes(s, v, &o, us, md) : fs_run(s, v, &o, NULL)) != 0) {
                printf("run %s %ld %s ERROR (memory, or a bound of this build exceeded)\n", s->cls, s->seed,
                       FS_VEHICLE_NAMES[v]);
                if (info) ticks_info(info, ticks, s->cls, s->seed, v, t, "run=ERROR", NULL, NULL, NULL);
            } else {
                report(s->cls, s->seed, v, &o, x);
                if (info)
                    ticks_info(info, ticks, s->cls, s->seed, v, t,
                               !x ? "run=NOREF" : t && !keep ? "unread=memory" : NULL, &o, us, md);
            }
            free(us);
            free(md);
        }
    }
    if (info) {
        int bad = ferror(info) != 0;
        if (fclose(info) != 0) {
            perror(info_path);
            bad = 1;
        }
        if (bad)
            fprintf(stderr, "fs_equiv: %s: the information could not be written in full (PLAN.md 6.4's reported "
                            "items, which decide nothing)\n", info_path);
    }
    return 0;
}
