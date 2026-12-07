/*
 * Not musl's. The copied exp_data.h includes <features.h>. The Makefile puts this empty one on the include
 * path of the QNX build only (-Isrc/math/musl/compat); the host build uses its system's own. fs_musl.h
 * defines "hidden", the one thing exp_data.h takes from it.
 */
