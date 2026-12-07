# Where these files come from

From NumPy 2.5.5, the version of the Python reference that produced RESULTS-3: the source tarball
`numpy-2.5.5.tar.gz` from PyPI, SHA-256
`5cddc243c75114ba845f01b1f87aca1572dbf7b6c2d88636ed3e1d2bccd7f1bf` (the digest PyPI lists; checked
on 30 November 2026).

| file here | in the tarball | SHA-256 |
|---|---|---|
| `ziggurat_constants.h` | `numpy/random/src/distributions/ziggurat_constants.h`, unchanged | `9f8b114014b8475777e88c6af80e126654fe0753693d6eabba365d3c4051236c` |
| `LICENSE-distributions.md` | `numpy/random/src/distributions/LICENSE.md` (NumPy's BSD licence; the ziggurat from Julia, MIT) | `469778be8f33d54e1bcaab28c281cc472916d2d273f835e55bc487d30503face` |
| `LICENSE-pcg64.md` | `numpy/random/src/pcg64/LICENSE.md` (PCG, MIT) | `e7d4f4fb20358f314210a892ae17351e04993813646f697ec387385ca2a36918` |
| `LICENSE-numpy.txt` | `LICENSE.txt` | `1be1df33863f97a7bc1c4d67980bd6c69c9a6fef0a5ee76e6ad6cb91e56e8491` |
| `LICENSE-seedseq.txt` | the licence at the top of `numpy/random/bit_generator.pyx` (SeedSequence, MIT) | (an excerpt of that file: no file of its own to hash) |
| `LICENSE-random.md` | `numpy/random/LICENSE.md` (NumPy's random module: NCSA and 3-clause BSD, Kevin Sheppard), unchanged | `103166b62b80443afb9eb3488e052ea06be0cff566b908f199e561fde49af19f` |
| `NOTICE-pcg64.txt` | the notice at the head of `numpy/random/src/pcg64/pcg64.h` and `pcg64.c` (Melissa O'Neill and Robert Kern; Apache 2.0, relicensed MIT in May 2019), unchanged, with a line saying where it is from | (written here) |

`../rng.c` ports from the same tarball, keeping their arithmetic exactly: `SeedSequence` and
`_int_to_uint32_array` (`numpy/random/bit_generator.pyx`), PCG64's seeding, step and output
(`numpy/random/src/pcg64/pcg64.h`, `pcg64.c`, `numpy/random/_pcg64.pyx`) and
`random_standard_normal` and `random_normal` (`numpy/random/src/distributions/distributions.c`).

`LICENSE-random.md` and `NOTICE-pcg64.txt` were added on 1 December 2026, after the independent review of the
public cut, from the same tarball (its SHA-256 checked again).
