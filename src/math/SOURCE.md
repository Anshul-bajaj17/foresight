# Where src/math's NumPy and Intel files come from

(musl's files are listed in [musl/SOURCE.md](musl/SOURCE.md).)

From NumPy 2.5.5, the version of the Python reference that produced RESULTS-3: the source tarball
`numpy-2.5.5.tar.gz` from PyPI, SHA-256
`5cddc243c75114ba845f01b1f87aca1572dbf7b6c2d88636ed3e1d2bccd7f1bf` (as in `src/rng/numpy/SOURCE.md`).

| file here | in the tarball | SHA-256 |
|---|---|---|
| `np_tanh.c` | ported from `simd_tanh_f64` in `numpy/_core/src/umath/loops_hyperbolic.dispatch.cpp.src` (its table `lut18x16` unchanged), which NumPy converted from Intel SVML's `numpy/_core/src/umath/svml/linux/avx512/svml_z0_tanh_d_la.s` | (a port) |
| `LICENSE-numpy-svml.txt` | `numpy/_core/src/umath/svml/LICENSE`, unchanged | `c17011467b4fe6e20fbfbeda4df09e58c2bca5480a063e55735a4000a379aad9` |
| `LICENSE-intel-svml.txt` | the notice at the head of `numpy/_core/src/umath/svml/linux/avx512/svml_z0_tanh_d_la.s` ("Copyright (C) 2023 Intel Corporation", "SPDX-License-Identifier: BSD-3-Clause"), unchanged, with the BSD-3-Clause text it names | (written here) |

Checked on 1 December 2026 against the tarball, whose SHA-256 was the one above.
