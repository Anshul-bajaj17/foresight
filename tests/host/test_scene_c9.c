/*
 * p.c9's text (viewer/DESIGN.md 3.5 and 3.7, PLAN.md decision 50): scene_c9_text() writes scene 4's sentence on
 * the AIs' outage with its four times made by feed_fixed with three decimals, never by the C library's printf,
 * so that the text is the same whatever C library a build has.
 *   - six cases whose expected texts were printed by Python 3 ("%.3f" % x): scene 4's own times, exact ties of
 *     the binary value (1.0625, 2.1875, 0.0625, 3.3125, 0.125), values near a tie, -0, -1 (the hazard never
 *     sensed) and a time above 10 s;
 *   - every x = k / 16 and every x = k / 1000 for k from 0 to 160,000: each of the four times in the text is
 *     the host C library's "%.3f" of x, which rounds the same way (ties of the binary value to even);
 *   - a buffer too small for the text gives a cut, terminated text and the length the whole text needs.
 *
 *   test_scene_c9
 */
#include <stdio.h>
#include <string.h>

#include "scene.h"
#include "test.h"

struct c9_case {
    double t_kill, t_restart, t_cmd;
    const char *hazard;
    double t_seen;
    const char *when;
    const char *want;
};

/* printed by Python 3: fmt % case, with fmt the sentence of SC_C9_FMT with "%.3f" for each time */
static const struct c9_case CASES[] = {
    {1.052, 1.508, 1.706, "child", 1.709, "after they command again",
     "In this scene the four AIs are killed at 1.052 s, restart at 1.508 s and command again at 1.706 s, and the "
     "child is first sensed at 1.709 s, after they command again"},
    {1.0625, 2.1875, 0.0625, "object", 3.3125, "before they are killed",
     "In this scene the four AIs are killed at 1.062 s, restart at 2.188 s and command again at 0.062 s, and the "
     "object is first sensed at 3.312 s, before they are killed"},
    {0.0005, 1.0005, 2.0005, "pedestrian", -1.0, "before they command again",
     "In this scene the four AIs are killed at 0.001 s, restart at 1.000 s and command again at 2.001 s, and the "
     "pedestrian is first sensed at -1.000 s, before they command again"},
    {4.5, 0.0, 1e-4, "child", 0.9995, "after they command again",
     "In this scene the four AIs are killed at 4.500 s, restart at 0.000 s and command again at 0.000 s, and the "
     "child is first sensed at 1.000 s, after they command again"},
    {1.0015, 2.0025, 3.0035, "object", 4.0045, "before they are killed",
     "In this scene the four AIs are killed at 1.002 s, restart at 2.002 s and command again at 3.003 s, and the "
     "object is first sensed at 4.005 s, before they are killed"},
    {-0.0, 12.3456, 99.9995, "child", 0.125, "after they command again",
     "In this scene the four AIs are killed at -0.000 s, restart at 12.346 s and command again at 99.999 s, and "
     "the child is first sensed at 0.125 s, after they command again"},
};

/* the text expected for four equal times x, from the host C library's "%.3f" */
static void with_printf(double x, char *out, size_t n)
{
    char t[64];
    snprintf(t, sizeof t, "%.3f", x);
    snprintf(out, n,
             "In this scene the four AIs are killed at %s s, restart at %s s and command again at %s s, and the "
             "child is first sensed at %s s, after they command again",
             t, t, t, t);
}

int main(void)
{
    char got[512], want[512];
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        const struct c9_case *c = &CASES[i];
        snprintf(t_context, sizeof t_context, "case %zu", i);
        int len = scene_c9_text(got, sizeof got, c->t_kill, c->t_restart, c->t_cmd, c->hazard, c->t_seen, c->when);
        T_CHECK(strcmp(got, c->want) == 0);
        T_CHECK(len == (int)strlen(c->want));
        if (strcmp(got, c->want) != 0) fprintf(stderr, "    got:  %s\n    want: %s\n", got, c->want);
    }
    unsigned long bad16 = 0, bad1000 = 0;
    for (int k = 0; k <= 160000; k++) {
        double xs[2] = {k / 16.0, k / 1000.0};
        for (int j = 0; j < 2; j++) {
            scene_c9_text(got, sizeof got, xs[j], xs[j], xs[j], "child", xs[j], "after they command again");
            with_printf(xs[j], want, sizeof want);
            if (strcmp(got, want) != 0) {
                if (j == 0) bad16++;
                else bad1000++;
                if (bad16 + bad1000 <= 5) fprintf(stderr, "    x = %.17g: got \"%s\"\n", xs[j], got);
            }
        }
    }
    t_context[0] = '\0';
    T_CHECK(bad16 == 0);
    T_CHECK(bad1000 == 0);
    char small[40];
    memset(small, 'x', sizeof small);
    int need = scene_c9_text(small, sizeof small, 1.052, 1.508, 1.706, "child", 1.709, "after they command again");
    T_CHECK(need == (int)strlen(CASES[0].want));
    T_CHECK(memchr(small, '\0', sizeof small) == small + sizeof small - 1);
    T_CHECK(strncmp(small, CASES[0].want, sizeof small - 1) == 0);
    printf("test_scene_c9: k / 16 and k / 1000 for k to 160000: %lu and %lu texts not the C library's \"%%.3f\"\n",
           bad16, bad1000);
    return t_report("test_scene_c9");
}
