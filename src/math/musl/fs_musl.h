/*
 * Included before anything else in every musl file copied into this directory: the Makefile compiles
 * them with -include src/math/musl/fs_musl.h. Not a musl file.
 *
 * It includes the system headers that the copies need, and only then renames every function they
 * define or call with an fs_ prefix. So the copies are compiled exactly as musl ships them, the system's
 * declarations are not touched, and the copies can never stand in for the C library's functions of the
 * same names (the host test H2 compares the two). sqrt and fabs are the processor's own instructions,
 * which are exact or correctly rounded.
 */
#ifndef FS_MUSL_H
#define FS_MUSL_H

#include <float.h>
#include <math.h>
#include <stdint.h>

/* musl marks its internal symbols hidden; here they are renamed instead (below). */
#define hidden

#define exp              fs_exp
#define log1p            fs_log1p
#define sin              fs_sin
#define cos              fs_cos
#define tan              fs_tan
#define atan             fs_atan
#define atan2            fs_atan2
#define asin             fs_asin
#define hypot            fs_hypot
#define scalbn           fs_scalbn
#define floor            fs_floor
#define __sin            fs__sin
#define __cos            fs__cos
#define __tan            fs__tan
#define __rem_pio2       fs__rem_pio2
#define __rem_pio2_large fs__rem_pio2_large
#define __exp_data       fs__exp_data
#define __math_oflow     fs__math_oflow
#define __math_uflow     fs__math_uflow
#define __math_xflow     fs__math_xflow
#define sqrt             __builtin_sqrt
#define fabs             __builtin_fabs

#include "../fs_math.h"

#endif
