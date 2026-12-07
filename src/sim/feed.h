/*
 * feed: the writer of the viewer's stream (viewer/DESIGN.md 3.7): JSON lines, one object per line.
 * Pure C11, no QNX headers, so that it is tested on the host (tests/host/test_feed.c) and is linked into
 * fs_rec on QNX. Adapted from Trimaran's demo/viewer_feed.[ch] (bcfe765, MIT): the
 * line-building calls, feed_use_buffer and feed_last_line for the tests. Two defects of the original are
 * fixed:
 *   - UTF-8: valid UTF-8 is copied through unchanged ("²" stays its two bytes); only '"', '\' and the
 *     control characters are escaped; invalid UTF-8 refuses the line (an error, never a silent change);
 *   - overflow: a line longer than FEED_LINE_MAX refuses the line; nothing of it is written.
 * A refused line is not written at all, is counted (feed_errors) and its reason kept (feed_last_error);
 * the caller decides what to do (fs_scene exits non-zero).
 *
 * A line is built with feed_begin(), members, feed_end(). Inside an object every member has a key;
 * inside an array the key is NULL.
 */
#ifndef FS_FEED_H
#define FS_FEED_H

#include <stdio.h>

#define FEED_LINE_MAX 262144                    /* the longest line, without its newline */
#define FEED_DEPTH 16                           /* containers open at once, the line's own included */

/* Lines go to out (NULL: nowhere); with feed_use_buffer(1) they are only kept for feed_last_line */
void feed_open(FILE *out);
void feed_use_buffer(int on);

/* the last line accepted (without its newline); "" before the first */
const char *feed_last_line(void);

/* lines refused since the last feed_reset, and why the last one was */
long feed_errors(void);
const char *feed_last_error(void);

/* forgets the line being built, the last line and the error count (not the output) */
void feed_reset(void);

void feed_begin(void);                                      /* the line's { */
int feed_end(void);                                         /* its }, then the line: 0, or -1 if refused */

void feed_obj(const char *key);                             /* "key": { */
void feed_arr(const char *key);                             /* "key": [ */
void feed_close(void);                                      /* the innermost } or ] */

void feed_str(const char *key, const char *v);              /* "key": "v"; v NULL writes null */
void feed_int(const char *key, long long v);                /* "key": v */
void feed_null(const char *key);                            /* "key": null */
void feed_bool(const char *key, int v);                     /* "key": true / false */
void feed_text(const char *key, const char *text, const char *attr);   /* "key": ["text", "attr"] */
void feed_hex(const char *key, double x);                   /* "key": "<float.hex(x)>" */

/* Python's float.hex(x): "0x1.8000000000000p+0", "0x0.0p+0", "-0x0.0000000000001p-1022", "inf", "nan";
   buf holds at least FEED_HEX_LEN bytes */
#define FEED_HEX_LEN 32
void feed_float_hex(double x, char *buf);

/* Python's "%.<decimals>f" % x, for decimals 0 to 3: the exact binary value of x rounded to that many decimals,
   halves to even, with a minus sign whenever x has its sign bit ("-0", "-0.0"); "inf", "-inf", "nan". Made with
   integer arithmetic on x's bits, so that a text of the stream is the same whatever C library a build has
   (viewer/DESIGN.md 3.7); |x| of 2^53 or more, or other decimals, are left to snprintf. buf holds at least
   FEED_FIXED_LEN bytes */
#define FEED_FIXED_LEN 48
void feed_fixed(double x, int decimals, char *buf);

#endif
