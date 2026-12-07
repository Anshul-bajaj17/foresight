/*
 * The math functions of the port (PLAN.md 1.5). tanh is NumPy's own float64 tanh, ported (np_tanh.c):
 * the reference computed every tanh with it. The others are copies of musl's, in src/math/musl/, renamed
 * with an fs_ prefix (the reference's sin, cos, tan, exp, arcsin and arctan2 are the C library's, and
 * musl's are within one ulp of them: H2). The host build and the QNX build compute with the same code, so
 * they get the same bits, and the C library's own functions are never called for these. sqrt and fabs are
 * not here: they are the processor's instructions (exact or correctly rounded) wherever they are used.
 */
#ifndef FS_MATH_H
#define FS_MATH_H

double fs_tanh(double x);          /* NumPy's (np_tanh.c) */
void fs_tanh_n(const double *x, double *y, int n);   /* fs_tanh on n values, the same bits, faster */
double fs_exp(double x);
double fs_log1p(double x);
double fs_sin(double x);
double fs_cos(double x);
double fs_tan(double x);
double fs_atan(double x);
double fs_atan2(double y, double x);
double fs_asin(double x);
double fs_hypot(double x, double y);
double fs_scalbn(double x, int n);
double fs_floor(double x);

#endif
