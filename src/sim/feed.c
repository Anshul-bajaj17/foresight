/* feed: the writer of the viewer's stream. feed.h says what is in it and how it differs from Trimaran's. */
#include "feed.h"

#include <stdint.h>
#include <string.h>

static FILE *out;
static int to_buffer;
static char line[FEED_LINE_MAX + 1];
static size_t len;
static char last[FEED_LINE_MAX + 1];
static long nerrors;
static const char *line_error;                  /* why the line being built will be refused; NULL if not */
static const char *last_error = "";

/* the containers open in the line being built: '{' or '[', and whether a member was written in each */
static char stack[FEED_DEPTH];
static int first[FEED_DEPTH];
static int depth;

static void fail(const char *why)
{
    if (!line_error) line_error = why;
}

static void put(const char *s, size_t n)
{
    if (line_error) return;
    if (n > FEED_LINE_MAX - len) {
        fail("line too long");
        return;
    }
    memcpy(line + len, s, n);
    len += n;
}

static void puts_(const char *s)
{
    put(s, strlen(s));
}

/* the length of the valid UTF-8 character at p (n bytes left), or 0: no overlong forms, no surrogates,
   nothing above U+10FFFF */
static size_t utf8_char(const unsigned char *p, size_t n)
{
    unsigned c = p[0];
    if (c < 0x80) return 1;
    size_t k = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (k == 0 || k > n) return 0;
    for (size_t i = 1; i < k; i++)
        if ((p[i] & 0xc0) != 0x80) return 0;
    if ((c == 0xe0 && p[1] < 0xa0) || (c == 0xed && p[1] >= 0xa0) || (c == 0xf0 && p[1] < 0x90) ||
        (c == 0xf4 && p[1] >= 0x90))
        return 0;
    return k;
}

/* a JSON string: '"', '\' and the control characters escaped, valid UTF-8 copied as it is */
static void str(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t n = strlen(s);
    put("\"", 1);
    while (n > 0) {
        unsigned c = *p;
        if (c == '"' || c == '\\') {
            char e[2] = {'\\', (char)c};
            put(e, 2);
            p++, n--;
        } else if (c < 0x20) {
            static const char *const NAMED = "\b\f\n\r\t";
            static const char *const LETTER = "bfnrt";
            const char *q = c ? strchr(NAMED, (int)c) : NULL;
            char e[8];
            if (q) {
                e[0] = '\\';
                e[1] = LETTER[q - NAMED];
                put(e, 2);
            } else {
                static const char HEX[] = "0123456789abcdef";
                memcpy(e, "\\u00", 4);
                e[4] = HEX[c >> 4];
                e[5] = HEX[c & 15];
                put(e, 6);
            }
            p++, n--;
        } else {
            size_t k = utf8_char(p, n);
            if (k == 0) {
                fail("invalid UTF-8");
                return;
            }
            put((const char *)p, k);
            p += k, n -= k;
        }
    }
    put("\"", 1);
}

/* a member's key (in an object) or nothing (in an array), with the comma before it */
static void key(const char *k)
{
    if (depth == 0) {
        fail("a member outside the line's object");
        return;
    }
    int in_obj = stack[depth - 1] == '{';
    if (in_obj != (k != NULL)) {
        fail(in_obj ? "a member without a key in an object" : "a key inside an array");
        return;
    }
    if (!first[depth - 1]) put(",", 1);
    first[depth - 1] = 0;
    if (k) {
        str(k);
        put(":", 1);
    }
}

static void open_(char brace)
{
    if (depth == FEED_DEPTH) {
        fail("containers nested too deep");
        return;
    }
    stack[depth] = brace;
    first[depth] = 1;
    depth++;
    put(&brace, 1);
}

void feed_open(FILE *f)
{
    out = f;
}

void feed_use_buffer(int on)
{
    to_buffer = on;
}

const char *feed_last_line(void)
{
    return last;
}

long feed_errors(void)
{
    return nerrors;
}

const char *feed_last_error(void)
{
    return last_error;
}

void feed_reset(void)
{
    len = 0;
    depth = 0;
    line_error = NULL;
    last[0] = '\0';
    nerrors = 0;
    last_error = "";
}

void feed_begin(void)
{
    len = 0;
    depth = 0;
    line_error = NULL;
    open_('{');
}

int feed_end(void)
{
    if (depth != 1 || stack[0] != '{') fail(depth > 1 ? "a container left open" : "the line's object closed");
    put("}", 1);
    depth = 0;
    if (!line_error && !to_buffer && out) {
        if (fwrite(line, 1, len, out) != len || fputc('\n', out) == EOF || fflush(out) != 0) fail("write failed");
    }
    if (line_error) {
        nerrors++;
        last_error = line_error;
        line_error = NULL;
        len = 0;
        return -1;
    }
    memcpy(last, line, len);
    last[len] = '\0';
    len = 0;
    return 0;
}

void feed_obj(const char *k)
{
    key(k);
    open_('{');
}

void feed_arr(const char *k)
{
    key(k);
    open_('[');
}

void feed_close(void)
{
    if (depth <= 1) {
        fail("a close without an open container");
        return;
    }
    depth--;
    put(stack[depth] == '{' ? "}" : "]", 1);
}

void feed_str(const char *k, const char *v)
{
    key(k);
    if (v)
        str(v);
    else
        puts_("null");
}

void feed_int(const char *k, long long v)
{
    char b[32];
    key(k);
    snprintf(b, sizeof b, "%lld", v);
    puts_(b);
}

void feed_null(const char *k)
{
    key(k);
    puts_("null");
}

void feed_bool(const char *k, int v)
{
    key(k);
    puts_(v ? "true" : "false");
}

void feed_text(const char *k, const char *text, const char *attr)
{
    feed_arr(k);
    feed_str(NULL, text);
    feed_str(NULL, attr);
    feed_close();
}

void feed_hex(const char *k, double x)
{
    char b[FEED_HEX_LEN];
    feed_float_hex(x, b);
    feed_str(k, b);
}

/* Python's float.hex: sign, "0x1." or "0x0." (subnormals and zero), 13 hexadecimal digits of the
   fraction (one, "0", for a zero), "p", the exponent with its sign; "inf", "-inf", "nan" */
void feed_float_hex(double x, char *buf)
{
    static const char HEX[] = "0123456789abcdef";
    uint64_t b;
    memcpy(&b, &x, sizeof b);
    int neg = (int)(b >> 63);
    int e = (int)((b >> 52) & 0x7ff);
    uint64_t m = b & ((UINT64_C(1) << 52) - 1);
    char *p = buf;
    if (e == 0x7ff) {
        strcpy(buf, m ? "nan" : neg ? "-inf" : "inf");
        return;
    }
    if (neg) *p++ = '-';
    if (e == 0 && m == 0) {
        strcpy(p, "0x0.0p+0");
        return;
    }
    memcpy(p, e == 0 ? "0x0." : "0x1.", 4);
    p += 4;
    for (int i = 12; i >= 0; i--) *p++ = HEX[(m >> (4 * i)) & 15];
    snprintf(p, (size_t)(FEED_HEX_LEN - (p - buf)), "p%+d", e == 0 ? -1022 : e - 1023);
}

/* Python's "%.<decimals>f" (feed.h). x is M 2^E exactly, M < 2^53; x 10^d is then M 10^d / 2^-E, M 10^d < 2^63,
   whose integer part q and remainder r against half of 2^-E give the rounding: up above the half, to even on it */
void feed_fixed(double x, int decimals, char *buf)
{
    static const uint64_t P10[4] = {1, 10, 100, 1000};
    uint64_t b;
    memcpy(&b, &x, sizeof b);
    int neg = (int)(b >> 63);
    int e = (int)((b >> 52) & 0x7ff);
    uint64_t m = b & ((UINT64_C(1) << 52) - 1);
    if (e == 0x7ff) {
        strcpy(buf, m ? "nan" : neg ? "-inf" : "inf");
        return;
    }
    if (decimals < 0 || decimals > 3 || e >= 1076) {   /* other decimals, or |x| >= 2^53 */
        snprintf(buf, FEED_FIXED_LEN, "%.*f", decimals, x);
        return;
    }
    uint64_t M = e ? m | (UINT64_C(1) << 52) : m;
    int E = (e ? e : 1) - 1075;                         /* <= 0 here */
    uint64_t P = P10[decimals], v = M * P, q;
    if (E == 0) {
        q = v;
    } else if (-E >= 64) {
        q = 0;                                          /* x 10^d < 2^63 / 2^64: below a half */
    } else {
        int s = -E;
        uint64_t r = v & ((UINT64_C(1) << s) - 1), half = UINT64_C(1) << (s - 1);
        q = v >> s;
        if (r > half || (r == half && (q & 1))) q++;
    }
    char *p = buf;
    if (neg) *p++ = '-';
    size_t room = (size_t)(FEED_FIXED_LEN - (p - buf));
    if (decimals == 0)
        snprintf(p, room, "%llu", (unsigned long long)q);
    else
        snprintf(p, room, "%llu.%0*llu", (unsigned long long)(q / P), decimals, (unsigned long long)(q % P));
}
