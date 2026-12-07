/*
 * The scenario file's reader (format: tools/export_scenarios.py, write_scenario).
 */
#include "scenario.h"

#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define MAXTOK 24

static int fail(char *err, size_t nerr, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, nerr, fmt, ap);
    va_end(ap);
    return -1;
}

/* a hexadecimal (or decimal) float; "none" when opt is given sets *opt = 0 */
static int num(const char *tok, double *v, int *opt)
{
    char *end;
    if (opt) {
        *opt = strcmp(tok, "none") != 0;
        if (!*opt) {
            *v = 0.0;
            return 1;
        }
    }
    errno = 0;
    *v = strtod(tok, &end);
    return *end == '\0' && end != tok && errno == 0;
}

static int inum(const char *tok, long lo, long hi, long *v)
{
    char *end;
    errno = 0;
    *v = strtol(tok, &end, 10);
    return *end == '\0' && end != tok && errno == 0 && *v >= lo && *v <= hi;
}

static int split(char *line, char *tok[MAXTOK])
{
    int n = 0;
    for (char *p = strtok(line, " \t\r\n"); p; p = strtok(NULL, " \t\r\n")) {
        if (n == MAXTOK) return -1;
        tok[n++] = p;
    }
    return n;
}

/* reads n floats from tok[1..n] into v */
static int nums(char **tok, int nt, int n, double *v)
{
    if (nt != n + 1) return 0;
    for (int i = 0; i < n; i++)
        if (!num(tok[1 + i], &v[i], NULL)) return 0;
    return 1;
}

int fs_scenario_read(FILE *f, struct fs_scenario *s, char *err, size_t nerr)
{
    char line[2048], *tok[MAXTOK];
    int nt, in = 0, car = 0, obj = 0, box = 0;
    unsigned seen = 0;
    enum { K_T = 1u << 0, K_N = 1u << 1, K_PHASE = 1u << 2, K_VREF = 1u << 3, K_MU = 1u << 4, K_KAPPA = 1u << 5,
           K_DELTA0 = 1u << 6, K_U0 = 1u << 7, K_SEED = 1u << 8, K_PARAMS = 1u << 9, K_X0 = 1u << 10,
           K_YIN = 1u << 11, K_CARS = 1u << 12, K_OBJS = 1u << 13, K_ONC = 1u << 14, K_PATCH = 1u << 15,
           K_GUST = 1u << 16, K_KILL = 1u << 17, K_BOXES = 1u << 18, K_ALL = (1u << 19) - 1 };

    memset(s, 0, sizeof *s);
    while (fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n') && !feof(f)) return fail(err, nerr, "a line longer than %zu bytes", sizeof line);
        if (line[0] == '#') continue;
        nt = split(line, tok);
        if (nt < 0) return fail(err, nerr, "too many fields on a line");
        if (nt == 0) continue;
        const char *k = tok[0];
        double v[16];
        long iv;
        if (!in) {
            if (strcmp(k, "scenario") != 0 || nt != 3) return fail(err, nerr, "expected 'scenario cls seed'");
            if (strlen(tok[1]) >= sizeof s->cls) return fail(err, nerr, "class name too long");
            strcpy(s->cls, tok[1]);
            if (!inum(tok[2], 0, 2147483647L, &iv)) return fail(err, nerr, "bad seed");
            s->seed = iv;
            in = 1;
            continue;
        }
        if (strcmp(k, "end") == 0) {
            if (seen != K_ALL) return fail(err, nerr, "%s %ld: missing fields (have %#x)", s->cls, s->seed, seen);
            if (car != s->ncars || obj != s->nobjs || box != s->nboxes)
                return fail(err, nerr, "%s %ld: car, obj or box lines missing", s->cls, s->seed);
            return 1;
        }
#define ONE(key, bit, field)                                                       \
    if (strcmp(k, key) == 0) {                                                     \
        if (!nums(tok, nt, 1, v)) return fail(err, nerr, "bad '%s' line", key);    \
        field = v[0];                                                              \
        seen |= bit;                                                               \
        continue;                                                                  \
    }
        ONE("T", K_T, s->T)
        ONE("phase", K_PHASE, s->phase)
        ONE("vref", K_VREF, s->vref)
        ONE("mu", K_MU, s->mu)
        ONE("kappa", K_KAPPA, s->kappa)
        ONE("delta0", K_DELTA0, s->delta0)
#undef ONE
        if (strcmp(k, "n_ticks") == 0) {
            if (nt != 2 || !inum(tok[1], 1, FS_MAX_TICKS, &iv)) return fail(err, nerr, "bad n_ticks");
            s->n_ticks = (int)iv;
            seen |= K_N;
        } else if (strcmp(k, "u0") == 0) {
            if (!nums(tok, nt, 2, s->u0)) return fail(err, nerr, "bad u0");
            seen |= K_U0;
        } else if (strcmp(k, "rng_seed") == 0) {
            char *end;
            errno = 0;
            if (nt != 2) return fail(err, nerr, "bad rng_seed");
            unsigned long long rs = strtoull(tok[1], &end, 10);
            if (*end != '\0' || errno != 0 || tok[1][0] == '-') return fail(err, nerr, "bad rng_seed");
            s->rng_seed = (uint64_t)rs;
            seen |= K_SEED;
        } else if (strcmp(k, "params") == 0) {
            if (!nums(tok, nt, 15, v)) return fail(err, nerr, "bad params");
            s->p = (struct fs_params){v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11],
                                      v[12], v[13], v[14]};
            seen |= K_PARAMS;
        } else if (strcmp(k, "x0") == 0) {
            if (!nums(tok, nt, NX, s->x0)) return fail(err, nerr, "bad x0");
            seen |= K_X0;
        } else if (strcmp(k, "yin") == 0) {
            if (nt != 2 || !num(tok[1], &s->yin, &s->has_yin)) return fail(err, nerr, "bad yin");
            seen |= K_YIN;
        } else if (strcmp(k, "cars") == 0) {
            if (nt != 2 || !inum(tok[1], 0, FS_MAX_CARS, &iv)) return fail(err, nerr, "bad cars (at most %d)", FS_MAX_CARS);
            s->ncars = (int)iv;
            seen |= K_CARS;
        } else if (strcmp(k, "car") == 0) {
            if (!(seen & K_CARS) || car >= s->ncars || !nums(tok, nt, 4, s->cars[car])) return fail(err, nerr, "bad car");
            car++;
        } else if (strcmp(k, "objs") == 0) {
            if (nt != 2 || !inum(tok[1], 0, FS_MAX_OBJS, &iv)) return fail(err, nerr, "bad objs (at most %d)", FS_MAX_OBJS);
            s->nobjs = (int)iv;
            seen |= K_OBJS;
        } else if (strcmp(k, "obj") == 0) {
            struct fs_obj_spec *o = &s->objs[obj];
            if (!(seen & K_OBJS) || obj >= s->nobjs || nt != 14 || !inum(tok[1], -1000000, 1000000, &iv))
                return fail(err, nerr, "bad obj");
            o->id = (int)iv;
            int ok = num(tok[2], &o->x, NULL) && num(tok[3], &o->y, NULL) && num(tok[4], &o->r, NULL) &&
                     num(tok[5], &o->ux, NULL) && num(tok[6], &o->uy, NULL) && num(tok[7], &o->vmax, NULL) &&
                     num(tok[8], &o->acc, NULL) && num(tok[9], &o->v0, NULL) &&
                     num(tok[10], &o->trig_dx, &o->has_trig_dx) && num(tok[11], &o->trig_t, &o->has_trig_t) &&
                     num(tok[12], &o->travel, &o->has_travel) && inum(tok[13], 0, 1, &iv);
            if (!ok) return fail(err, nerr, "bad obj");
            o->appear = (int)iv;
            obj++;
        } else if (strcmp(k, "onc") == 0) {
            s->has_onc = !(nt == 2 && strcmp(tok[1], "none") == 0);
            if (s->has_onc) {
                if (!nums(tok, nt, 2, v)) return fail(err, nerr, "bad onc");
                s->onc_front = v[0], s->onc_v = v[1];
            }
            seen |= K_ONC;
        } else if (strcmp(k, "patch") == 0) {
            s->has_patch = !(nt == 2 && strcmp(tok[1], "none") == 0);
            if (s->has_patch) {
                if (!nums(tok, nt, 3, v)) return fail(err, nerr, "bad patch");
                s->patch_s0 = v[0], s->patch_len = v[1], s->patch_mu = v[2];
            }
            seen |= K_PATCH;
        } else if (strcmp(k, "gust") == 0) {
            s->has_gust = !(nt == 2 && strcmp(tok[1], "none") == 0);
            if (s->has_gust) {
                if (!nums(tok, nt, 5, v)) return fail(err, nerr, "bad gust");
                s->gust_t0 = v[0], s->gust_dur = v[1], s->gust_rise = v[2], s->gust_F = v[3], s->gust_arm = v[4];
            }
            seen |= K_GUST;
        } else if (strcmp(k, "kill") == 0) {
            s->has_kill = !(nt == 2 && strcmp(tok[1], "none") == 0);
            if (s->has_kill) {
                if (!nums(tok, nt, 2, v)) return fail(err, nerr, "bad kill");
                s->t_kill = v[0], s->t_restart = v[1];
            }
            seen |= K_KILL;
        } else if (strcmp(k, "boxes") == 0) {
            if (nt != 2 || !inum(tok[1], 0, FS_MAX_BOXES, &iv)) return fail(err, nerr, "bad boxes (at most %d)", FS_MAX_BOXES);
            s->nboxes = (int)iv;
            seen |= K_BOXES;
        } else if (strcmp(k, "box") == 0) {
            if (!(seen & K_BOXES) || box >= s->nboxes || !nums(tok, nt, 4, s->boxes[box])) return fail(err, nerr, "bad box");
            box++;
        } else {
            return fail(err, nerr, "unknown field '%s'", k);
        }
    }
    if (in) return fail(err, nerr, "%s %ld: the file ends inside it", s->cls, s->seed);
    return 0;
}

int fs_scenario_find(const char *path, const char *cls, long seed, struct fs_scenario *s, char *err, size_t nerr)
{
    FILE *f = fopen(path, "r");
    int r;
    if (!f) return fail(err, nerr, "cannot open %s", path);
    while ((r = fs_scenario_read(f, s, err, nerr)) == 1) {
        if (strcmp(s->cls, cls) == 0 && s->seed == seed) break;
    }
    fclose(f);
    if (r == 0) snprintf(err, nerr, "%s %ld is not in %s", cls, seed, path);
    return r;
}
