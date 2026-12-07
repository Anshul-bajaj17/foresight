/*
 * The stream writer (src/sim/feed.c; viewer/DESIGN.md 3.7), against its two required properties and the
 * format:
 *   - UTF-8: "²" is written as its two bytes, never escaped or re-encoded; invalid UTF-8 refuses the line;
 *   - overflow: a line longer than FEED_LINE_MAX refuses the line, which is counted and not written;
 *   - every line written parses as one JSON object (a strict parser of this file's own, RFC 8259);
 *   - bad nesting refuses the line;
 *   - feed_float_hex is Python's float.hex (values printed by Python 3.12);
 *   - feed_fixed is Python's "%.<d>f" for d 0 to 3 (the table's strings printed by Python 3.14): ties of the
 *     binary value to even, the sign of -0 kept; and on every x = n / 1000 for |n| up to 300,000 (the stream's
 *     times), those times 3.6, and a million pseudo-random values, the host C library's "%.<d>f", which rounds
 *     the same way. feed_fixed makes its digits with integer arithmetic, so that the stream's texts are the
 *     same whatever C library a build has (viewer/DESIGN.md 3.7).
 *
 *   test_feed
 */
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "feed.h"
#include "test.h"

/* ---------------------------------------------------------------- a strict JSON parser, for the checks */

struct jp {
    const unsigned char *p, *end;
    int depth;
};

static int jp_value(struct jp *j);

static void jp_ws(struct jp *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++;
}

/* one UTF-8 character at p (n bytes left): its length, or 0 if invalid (overlong, surrogate, > U+10FFFF) */
static int utf8_len(const unsigned char *p, size_t n)
{
    unsigned c = p[0];
    if (c < 0x80) return 1;
    int len = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (len == 0 || (size_t)len > n) return 0;
    for (int i = 1; i < len; i++)
        if ((p[i] & 0xc0) != 0x80) return 0;
    if (c == 0xe0 && p[1] < 0xa0) return 0;
    if (c == 0xed && p[1] >= 0xa0) return 0;
    if (c == 0xf0 && p[1] < 0x90) return 0;
    if (c == 0xf4 && p[1] >= 0x90) return 0;
    return len;
}

static int jp_string(struct jp *j)
{
    if (j->p >= j->end || *j->p != '"') return 0;
    j->p++;
    while (j->p < j->end) {
        unsigned c = *j->p;
        if (c == '"') {
            j->p++;
            return 1;
        }
        if (c < 0x20) return 0;
        if (c == '\\') {
            j->p++;
            if (j->p >= j->end) return 0;
            c = *j->p++;
            if (c == 'u') {
                for (int i = 0; i < 4; i++, j->p++)
                    if (j->p >= j->end || !strchr("0123456789abcdefABCDEF", *j->p) || *j->p == 0) return 0;
            } else if (!strchr("\"\\/bfnrt", (int)c) || c == 0) {
                return 0;
            }
            continue;
        }
        int n = utf8_len(j->p, (size_t)(j->end - j->p));
        if (n == 0) return 0;
        j->p += n;
    }
    return 0;
}

static int jp_digits(struct jp *j)
{
    const unsigned char *s = j->p;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') j->p++;
    return j->p > s;
}

static int jp_number(struct jp *j)
{
    if (j->p < j->end && *j->p == '-') j->p++;
    if (j->p < j->end && *j->p == '0') {
        j->p++;
    } else if (!jp_digits(j)) {
        return 0;
    }
    if (j->p < j->end && *j->p == '.') {
        j->p++;
        if (!jp_digits(j)) return 0;
    }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        j->p++;
        if (j->p < j->end && (*j->p == '+' || *j->p == '-')) j->p++;
        if (!jp_digits(j)) return 0;
    }
    return 1;
}

static int jp_word(struct jp *j, const char *w)
{
    size_t n = strlen(w);
    if ((size_t)(j->end - j->p) < n || memcmp(j->p, w, n) != 0) return 0;
    j->p += n;
    return 1;
}

static int jp_container(struct jp *j, char open, char close, int keyed)
{
    if (++j->depth > 64) return 0;
    j->p++;                                         /* the opening brace */
    (void)open;
    jp_ws(j);
    if (j->p < j->end && *j->p == close) {
        j->p++;
        j->depth--;
        return 1;
    }
    for (;;) {
        jp_ws(j);
        if (keyed) {
            if (!jp_string(j)) return 0;
            jp_ws(j);
            if (j->p >= j->end || *j->p != ':') return 0;
            j->p++;
        }
        if (!jp_value(j)) return 0;
        jp_ws(j);
        if (j->p >= j->end) return 0;
        if (*j->p == ',') {
            j->p++;
            continue;
        }
        if (*j->p == close) {
            j->p++;
            j->depth--;
            return 1;
        }
        return 0;
    }
}

static int jp_value(struct jp *j)
{
    jp_ws(j);
    if (j->p >= j->end) return 0;
    switch (*j->p) {
    case '{': return jp_container(j, '{', '}', 1);
    case '[': return jp_container(j, '[', ']', 0);
    case '"': return jp_string(j);
    case 't': return jp_word(j, "true");
    case 'f': return jp_word(j, "false");
    case 'n': return jp_word(j, "null");
    default: return jp_number(j);
    }
}

/* one line (no newline): exactly one JSON object, starting with '{' */
static int is_json_object(const char *s, size_t n)
{
    struct jp j = {(const unsigned char *)s, (const unsigned char *)s + n, 0};
    if (n == 0 || s[0] != '{') return 0;
    if (!jp_value(&j)) return 0;
    jp_ws(&j);
    return j.p == j.end;
}

static int js(const char *s)
{
    return is_json_object(s, strlen(s));
}

/* --------------------------------------------------------------------------------------------- tests */

/* memmem, which C11 does not have */
static int has(const char *h, size_t n, const char *needle)
{
    size_t m = strlen(needle);
    for (size_t i = 0; m <= n && i <= n - m; i++)
        if (memcmp(h + i, needle, m) == 0) return 1;
    return 0;
}

static char *slurp(FILE *f, size_t *n)
{
    long len;
    fflush(f);
    if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) return NULL;
    char *b = malloc((size_t)len + 1);
    if (!b) return NULL;
    *n = fread(b, 1, (size_t)len, f);
    b[*n] = '\0';
    return b;
}

static void check_parser_itself(void)
{
    /* the checker must refuse what is not JSON, or it proves nothing */
    snprintf(t_context, sizeof t_context, "the test's own JSON parser");
    T_CHECK(js("{}"));
    T_CHECK(js("{\"a\":[1,-2.5e3,\"x\\u00b2 \xc2\xb2\",null,true,{}]}"));
    T_CHECK(!js("{\"a\":1,}"));
    T_CHECK(!js("{\"a\":01}"));
    T_CHECK(!js("{\"a\":\"\x01\"}"));
    T_CHECK(!js("{\"a\":\"\xc3\"}"));
    T_CHECK(!js("{\"a\":\"\xed\xa0\x80\"}"));
    T_CHECK(!js("{\"a\":1}{}"));
    T_CHECK(!js("[1]"));
    T_CHECK(!js("{\"a\":\"x\\q\"}"));
    t_context[0] = '\0';
}

static void check_hex(void)
{
    static const struct {
        double x;
        const char *s;
    } C[] = {
        {1.0, "0x1.0000000000000p+0"},
        {0.0, "0x0.0p+0"},
        {-0.0, "-0x0.0p+0"},
        {0x1p-1074, "0x0.0000000000001p-1022"},
        {0x1.d0624dd2f1816p+1, "0x1.d0624dd2f1816p+1"},
        {0.1, "0x1.999999999999ap-4"},
        {-2.5, "-0x1.4000000000000p+1"},
        {0x1p-1022, "0x1.0000000000000p-1022"},
        {0x0.fffffffffffffp-1022, "0x0.fffffffffffffp-1022"},
        {0x1.fffffffffffffp+1023, "0x1.fffffffffffffp+1023"},
        {1.87, "0x1.deb851eb851ecp+0"},
        {4.766620500828359, "0x1.31104f6ee00f7p+2"},
    };
    char buf[FEED_HEX_LEN];
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) {
        snprintf(t_context, sizeof t_context, "float.hex case %zu: %s", i, C[i].s);
        memset(buf, 'X', sizeof buf);
        feed_float_hex(C[i].x, buf);
        T_CHECK(strcmp(buf, C[i].s) == 0);
    }
    snprintf(t_context, sizeof t_context, "float.hex of inf, -inf, nan");
    feed_float_hex(INFINITY, buf);
    T_CHECK(strcmp(buf, "inf") == 0);
    feed_float_hex(-INFINITY, buf);
    T_CHECK(strcmp(buf, "-inf") == 0);
    feed_float_hex(NAN, buf);
    T_CHECK(strcmp(buf, "nan") == 0);
    t_context[0] = '\0';
}

static void check_fixed(void)
{
    static const struct {
        double x;
        int d;
        const char *s;
    } C[] = {
        {0x1.0000000000000p-3, 2, "0.12"},
        {0x1.8000000000000p-2, 2, "0.38"},
        {0x1.4000000000000p-1, 2, "0.62"},
        {0x1.c000000000000p-1, 2, "0.88"},
        {0x1.147ae147ae148p-3, 2, "0.14"},
        {0x1.28f5c28f5c28fp-3, 2, "0.14"},
        {0x1.3d70a3d70a3d7p-3, 2, "0.15"},
        {0x1.51eb851eb851fp-3, 2, "0.17"},
        {0x1.0147ae147ae14p+0, 2, "1.00"},
        {0x1.5666666666666p+1, 2, "2.67"},
        {0x1.4000000000000p+1, 0, "2"},
        {0x1.c000000000000p+1, 0, "4"},
        {0x1.0000000000000p-1, 0, "0"},
        {0x1.8000000000000p+0, 0, "2"},
        {-0x1.0000000000000p-1, 0, "-0"},
        {-0x1.999999999999ap-2, 0, "-0"},
        {0x0.0p+0, 0, "0"},
        {-0x0.0p+0, 1, "-0.0"},
        {0x1.0000000000000p-2, 1, "0.2"},
        {0x1.6666666666666p-2, 1, "0.3"},
        {0x1.ccccccccccccdp-2, 1, "0.5"},
        {-0x1.2000000000000p+1, 1, "-2.2"},
        {-0x1.0333333333333p+2, 1, "-4.0"},
        {-0x1.f99999999999ap+1, 1, "-4.0"},
        {0x1.0624dd2f1a9fcp-11, 3, "0.001"},
        {0x1.89374bc6a7efap-10, 3, "0.002"},
        {0x1.56e1fc2f8f359p-997, 3, "0.000"},
        {0x0.0000000000001p-1022, 2, "0.00"},
        {-0x1.56e1fc2f8f359p-997, 1, "-0.0"},
        {0x1.f3fffcb923a2ap+9, 3, "1000.000"},
        {0x1.edd374bc6a7f0p+6, 3, "123.457"},
        {0x1.2000000000000p+5, 0, "36"},
        {0x1.9000000000000p+5, 0, "50"},
        {0x1.8ffffffffffffp+5, 0, "50"},
        {0x1.9999999999999p-5, 1, "0.0"},
        {0x1.fffffffffffffp+52, 0, "9007199254740991"},
        {0x1.0000000000002p+52, 0, "4503599627370498"},
        {0x1.2d68720000000p+20, 2, "1234567.12"},
    };
    char buf[FEED_FIXED_LEN], want[FEED_FIXED_LEN];
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) {
        snprintf(t_context, sizeof t_context, "fixed case %zu: %a with %d decimals, Python's %s", i, C[i].x, C[i].d,
                 C[i].s);
        memset(buf, 'X', sizeof buf);
        feed_fixed(C[i].x, C[i].d, buf);
        T_CHECK(strcmp(buf, C[i].s) == 0);
    }
    snprintf(t_context, sizeof t_context, "fixed of inf, -inf, nan");
    feed_fixed(INFINITY, 1, buf);
    T_CHECK(strcmp(buf, "inf") == 0);
    feed_fixed(-INFINITY, 0, buf);
    T_CHECK(strcmp(buf, "-inf") == 0);
    feed_fixed(NAN, 2, buf);
    T_CHECK(strcmp(buf, "nan") == 0);
    /* against the host's printf, which rounds as Python does: the stream's times (ms / 1000), the same times 3.6
       (as km/h are made), and pseudo-random values; one check per family and decimals, failures named */
    unsigned long bad = 0, n_all = 0;
    for (int d = 0; d <= 3; d++) {
        for (long n = -300000; n <= 300000; n++) {
            double xs[2] = {(double)n / 1000.0, (double)n / 1000.0 * 3.6};
            for (int j = 0; j < 2; j++) {
                feed_fixed(xs[j], d, buf);
                snprintf(want, sizeof want, "%.*f", d, xs[j]);
                n_all++;
                if (strcmp(buf, want) != 0 && bad++ < 5)
                    fprintf(stderr, "  feed_fixed(%a, %d) = \"%s\", printf \"%s\"\n", xs[j], d, buf, want);
            }
        }
    }
    uint64_t r = 0x9e3779b97f4a7c15u;
    for (long i = 0; i < 1000000; i++) {
        r = r * 6364136223846793005u + 1442695040888963407u;
        double x = ((double)(r >> 11) / 9007199254740992.0 - 0.5) * 4000.0;
        int d = (int)(r >> 3) & 3;
        feed_fixed(x, d, buf);
        snprintf(want, sizeof want, "%.*f", d, x);
        n_all++;
        if (strcmp(buf, want) != 0 && bad++ < 5)
            fprintf(stderr, "  feed_fixed(%a, %d) = \"%s\", printf \"%s\"\n", x, d, buf, want);
    }
    snprintf(t_context, sizeof t_context, "fixed against the host's printf: %lu of %lu differ", bad, n_all);
    T_CHECK(bad == 0);
    t_context[0] = '\0';
}

int main(void)
{
    FILE *f = tmpfile();
    size_t n;
    if (!f) {
        perror("tmpfile");
        return 2;
    }
    check_parser_itself();
    check_hex();
    check_fixed();

    feed_reset();
    feed_open(f);
    feed_use_buffer(0);

    /* 1. a line with every kind of member, nested, escapes and "²" */
    snprintf(t_context, sizeof t_context, "a line with every kind of member");
    feed_begin();
    feed_str("t", "scene");
    feed_int("scene", 1);
    feed_int("min", LLONG_MIN);
    feed_null("kill");
    feed_bool("fixture", 1);
    feed_bool("no", 0);
    feed_str("none", NULL);
    feed_hex("s0_hex", 1.87);
    feed_obj("labels");
    feed_text("p.col.ph5", "-5 m/s\xc2\xb2", "muted");
    feed_text("q", "a \"quote\", a \\ and\ttab\nnewline \x01 \x1f", "ink");
    feed_close();
    feed_arr("parked");
    feed_arr(NULL);
    feed_int(NULL, -4130);
    feed_int(NULL, 410);
    feed_close();
    feed_arr(NULL);
    feed_close();
    feed_close();
    feed_arr("veh");
    feed_obj(NULL);
    feed_int("f", 20520);
    feed_arr("ticks");
    feed_arr(NULL);
    feed_int(NULL, 18700);
    feed_str(NULL, "seen");
    feed_close();
    feed_close();
    feed_close();
    feed_close();
    T_CHECK(feed_end() == 0);
    const char *want1 =
        "{\"t\":\"scene\",\"scene\":1,\"min\":-9223372036854775808,\"kill\":null,\"fixture\":true,\"no\":false,"
        "\"none\":null,\"s0_hex\":\"0x1.deb851eb851ecp+0\",\"labels\":{\"p.col.ph5\":[\"-5 m/s\xc2\xb2\",\"muted\"],"
        "\"q\":[\"a \\\"quote\\\", a \\\\ and\\ttab\\nnewline \\u0001 \\u001f\",\"ink\"]},"
        "\"parked\":[[-4130,410],[]],\"veh\":[{\"f\":20520,\"ticks\":[[18700,\"seen\"]]}]}";
    T_CHECK(strcmp(feed_last_line(), want1) == 0);
    if (strcmp(feed_last_line(), want1) != 0) fprintf(stderr, "    got:  %s\n    want: %s\n", feed_last_line(), want1);
    T_CHECK(strstr(feed_last_line(), "m/s\xc2\xb2") != NULL);         /* "²" as its two bytes */
    T_CHECK(strstr(feed_last_line(), "\\u00b2") == NULL && strstr(feed_last_line(), "\\u00c2") == NULL);
    T_CHECK(feed_errors() == 0);

    /* 2. invalid UTF-8 refuses the line, which is counted and not written */
    static const char *const BAD[] = {"\xc3", "a\xff", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\x80",
                                      "\xe2\x82", "x\xe0\x80\x80"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        snprintf(t_context, sizeof t_context, "invalid UTF-8 case %zu", i);
        long e = feed_errors();
        feed_begin();
        feed_str("t", "event");
        feed_text("k", BAD[i], "ink");
        T_CHECK(feed_end() == -1);
        T_CHECK(feed_errors() == e + 1);
        T_CHECK(strstr(feed_last_error(), "UTF-8") != NULL);
    }
    snprintf(t_context, sizeof t_context, "an invalid key is refused too");
    feed_begin();
    feed_int("\xff", 1);
    T_CHECK(feed_end() == -1);

    /* 3. overflow: a line longer than FEED_LINE_MAX is refused and not written; the next one is fine */
    snprintf(t_context, sizeof t_context, "overflow");
    char *big = malloc(FEED_LINE_MAX + 2);
    if (!big) return 2;
    memset(big, 'a', FEED_LINE_MAX + 1);
    big[FEED_LINE_MAX + 1] = '\0';
    long e = feed_errors();
    feed_begin();
    feed_str("t", "frame");
    feed_str("big", big);
    T_CHECK(feed_end() == -1);
    T_CHECK(feed_errors() == e + 1);
    T_CHECK(strstr(feed_last_error(), "long") != NULL);
    /* exactly at the limit is accepted: {"b":"<x>"} is 8 bytes plus the string */
    big[FEED_LINE_MAX - 8] = '\0';
    feed_begin();
    feed_str("b", big);
    T_CHECK(feed_end() == 0);
    T_CHECK(strlen(feed_last_line()) == FEED_LINE_MAX);
    big[FEED_LINE_MAX - 8] = 'a';                  /* one byte more */
    big[FEED_LINE_MAX - 7] = '\0';
    feed_begin();
    feed_str("b", big);
    T_CHECK(feed_end() == -1);
    free(big);
    feed_begin();
    feed_str("t", "event");
    feed_int("tick", 1417);
    T_CHECK(feed_end() == 0);
    T_CHECK(strcmp(feed_last_line(), "{\"t\":\"event\",\"tick\":1417}") == 0);

    /* 4. bad nesting is refused */
    snprintf(t_context, sizeof t_context, "bad nesting");
    feed_begin();
    feed_obj("a");
    T_CHECK(feed_end() == -1);
    feed_begin();
    feed_close();
    feed_close();
    T_CHECK(feed_end() == -1);
    feed_begin();
    for (int i = 0; i < FEED_DEPTH + 2; i++) feed_arr(i == 0 ? "deep" : NULL);
    for (int i = 0; i < FEED_DEPTH + 2; i++) feed_close();
    T_CHECK(feed_end() == -1);
    feed_begin();
    feed_int(NULL, 1);                              /* a member without a key in an object */
    T_CHECK(feed_end() == -1);
    feed_begin();
    feed_arr("a");
    feed_int("k", 1);                               /* a key inside an array */
    feed_close();
    T_CHECK(feed_end() == -1);

    /* 5. the file holds exactly the lines accepted, each one JSON object; nothing of a refused line */
    snprintf(t_context, sizeof t_context, "the lines written");
    char *all = slurp(f, &n);
    T_CHECK(all != NULL);
    if (all) {
        int lines = 0, bad = 0;
        for (char *p = all, *nl; p < all + n; p = nl + 1) {
            nl = memchr(p, '\n', (size_t)(all + n - p));
            if (!nl) {
                bad++;                              /* a last line without its newline */
                break;
            }
            lines++;
            if (!is_json_object(p, (size_t)(nl - p))) bad++;
        }
        T_CHECK(lines == 3);
        T_CHECK(bad == 0);
        T_CHECK(!has(all, n, "frame"));     /* the overflowing line left nothing */
        T_CHECK(!has(all, n, "\xff"));
        T_CHECK(has(all, n, "\\u00"));     /* the control characters, escaped */
        free(all);
    }

    /* 6. with the buffer only, nothing reaches the file */
    snprintf(t_context, sizeof t_context, "feed_use_buffer");
    feed_use_buffer(1);
    feed_begin();
    feed_str("t", "buffered");
    T_CHECK(feed_end() == 0);
    T_CHECK(strcmp(feed_last_line(), "{\"t\":\"buffered\"}") == 0);
    all = slurp(f, &n);
    T_CHECK(all != NULL && !has(all, n, "buffered"));
    free(all);
    fclose(f);
    t_context[0] = '\0';
    return t_report("test_feed");
}
