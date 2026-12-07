/*
 * H10 (PLAN.md 9.1): the brake rules in closed loop against the reference. For each run recorded in
 * build/data/h10_rules.txt (tools/record_inputs.py rules: brake-lane and brake-ttc-hand on the child,
 * object, benign and ooc scenarios of the equivalence set, 442 runs), the C closed loop (src/sim/run.c:
 * the world, the AI's command and timing, the rule) runs the same scenario (tests/data/scenarios-equiv.txt)
 * and must trigger and release in exactly the same ticks.
 *
 *   test_rules [build/data/h10_rules.txt [tests/data/scenarios-equiv.txt [first count]]]
 *
 * first and count select a part of the runs (for a quick check); by default all of them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "run.h"
#include "scenario.h"
#include "test.h"

#define MAX_SCN 400

static int parse_ticks(const char *s, const char *key, int *k, int max)
{
    size_t n = strlen(key);
    int c = 0;
    if (strncmp(s, key, n) != 0) return -1;
    s += n;
    if (strcmp(s, "-") == 0) return 0;
    while (*s && c < max) {
        char *end;
        k[c++] = (int)strtol(s, &end, 10);
        if (end == s) return -1;
        s = *end == ',' ? end + 1 : end;
    }
    return c;
}

static void list(char *buf, size_t n, const int *k, int c)
{
    size_t o = 0;
    buf[0] = '\0';
    for (int i = 0; i < c && o + 12 < n; i++) o += (size_t)snprintf(buf + o, n - o, "%s%d", i ? "," : "", k[i]);
    if (c == 0) snprintf(buf, n, "-");
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build/data/h10_rules.txt";
    const char *spath = argc > 2 ? argv[2] : "tests/data/scenarios-equiv.txt";
    long first = argc > 3 ? atol(argv[3]) : 0, count = argc > 4 ? atol(argv[4]) : 1000000;
    static struct fs_scenario scn[MAX_SCN];
    char err[256], line[8192];
    int nscn = 0, r;
    long idx = 0, runs = 0, same = 0, ntrig = 0;

    FILE *sf = fopen(spath, "r");
    if (!sf) {
        perror(spath);
        return 2;
    }
    while (nscn < MAX_SCN && (r = fs_scenario_read(sf, &scn[nscn], err, sizeof err)) == 1) nscn++;
    fclose(sf);
    T_CHECK(nscn == 301);
    FILE *f = fopen(path, "r");
    if (!f) {
        perror(path);
        fprintf(stderr, "make the reference data first: tools/record_inputs.py rules\n");
        return 2;
    }
    while (fgets(line, sizeof line, f)) {
        char cls[32], veh[32], trs[4096], rls[4096];
        long seed;
        int rt[FS_MAX_EVENTS], rr[FS_MAX_EVENTS], nt, nr, v, i;
        if (line[0] == '#') continue;
        if (sscanf(line, "%31s %ld %31s %4095s %4095s", cls, &seed, veh, trs, rls) != 5) continue;
        if (idx++ < first || idx > first + count) continue;
        nt = parse_ticks(trs, "trig=", rt, FS_MAX_EVENTS);
        nr = parse_ticks(rls, "rel=", rr, FS_MAX_EVENTS);
        v = fs_vehicle_index(veh);
        for (i = 0; i < nscn; i++)
            if (strcmp(scn[i].cls, cls) == 0 && scn[i].seed == seed) break;
        snprintf(t_context, sizeof t_context, "%s %ld %s", cls, seed, veh);
        T_CHECK(nt >= 0 && nr >= 0 && (v == FS_VEH_LANE || v == FS_VEH_TTC_HAND) && i < nscn);
        if (nt < 0 || nr < 0 || v < 0 || i == nscn) continue;
        struct fs_outcome o;
        T_CHECK(fs_run(&scn[i], v, &o, NULL) == 0);
        int ok = o.ntrig == nt && o.nrel == nr && memcmp(o.trig_k, rt, sizeof(int) * (size_t)nt) == 0 &&
                 memcmp(o.rel_k, rr, sizeof(int) * (size_t)nr) == 0;
        if (!ok && runs - same < 20) {
            char a[512], b[512], c[512], d[512];
            list(a, sizeof a, o.trig_k, o.ntrig), list(b, sizeof b, rt, nt);
            list(c, sizeof c, o.rel_k, o.nrel), list(d, sizeof d, rr, nr);
            fprintf(stderr, "%s %ld %s: trig %s (reference %s), rel %s (reference %s)\n", cls, seed, veh, a, b, c, d);
        }
        T_CHECK(ok);
        runs++;
        same += ok;
        ntrig += nt;
    }
    fclose(f);
    t_context[0] = '\0';
    if (first == 0 && count >= 1000000) T_CHECK(runs == 442);
    printf("H10: %ld runs, %ld with the reference's trigger and release ticks; %ld triggers in the reference\n", runs,
           same, ntrig);
    return t_report("test_rules (H10)");
}
