# Where these files come from

They are copied unchanged from musl 1.2.6, under musl's MIT licence (`COPYRIGHT`, also copied; some
files carry their own Sun Microsystems or Arm notices, kept as they are). Not musl's: `libm.h` (the
helpers the copies take from musl's internal header, see the file), `fs_musl.h` (included before each
copy by the Makefile: it renames every function with an `fs_` prefix) and `compat/features.h` (an empty
`<features.h>`, which `exp_data.h` includes, given to the QNX build only; see the file).

- Tarball: `musl_1.2.6.orig.tar.gz` from Debian's archive (`deb.debian.org/debian/pool/main/m/musl/`),
  SHA-256 `d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a`.
- Signature: `musl_1.2.6.orig.tar.gz.asc` was checked on 30 November 2026 with musl's release key
  (fingerprint `8364 8929 0BB6 B70F 99FF DA05 56BC DB59 3020 450F`, "musl libc <musl@libc.org>"),
  taken from Debian's `debian/upstream/signing-key.asc`. Result: a good signature.

| file | path in the tarball | SHA-256 |
|---|---|---|
| `COPYRIGHT` | `musl-1.2.6/COPYRIGHT` | `b870108ec5e7790e9f9919064f1b9421d62d5f9b0e6c230c6adf7ea2da62e97b` |
| `__cos.c` | `musl-1.2.6/src/math/__cos.c` | `3f0f774aab60a18d7ef935ffdf121bcda17cbadabff14096c614da22e31a42c1` |
| `__math_oflow.c` | `musl-1.2.6/src/math/__math_oflow.c` | `74669de53bc4b250183cfa262a8a03ee8106f33a83e3aca6b217bafc7363b83c` |
| `__math_uflow.c` | `musl-1.2.6/src/math/__math_uflow.c` | `9a841197bbe9ade9bbd684f8bc65424a97c481d37dabb9fa1790bafe7959034a` |
| `__math_xflow.c` | `musl-1.2.6/src/math/__math_xflow.c` | `5feafe10347636884a071a5096f912d5ca4a0939844804ca09b88241405648ad` |
| `__rem_pio2.c` | `musl-1.2.6/src/math/__rem_pio2.c` | `938329e0939cd83ee2185a52154b41242f618d4a6df1b08395f344da33d4f1e6` |
| `__rem_pio2_large.c` | `musl-1.2.6/src/math/__rem_pio2_large.c` | `b97f19fb5951c83a0c10506fab35646caefde13bd03100ad2af55ef00af0b9fb` |
| `__sin.c` | `musl-1.2.6/src/math/__sin.c` | `f3a37ef9bcfb8a2f9c809d8c7f1aa2c17c8c3319ad7fb2fe7c0a6284ea8859d2` |
| `__tan.c` | `musl-1.2.6/src/math/__tan.c` | `e18b65b69fced8dbb2d3ed1a3dc6daea0e9f857f2762f274380bd89a6f89d2c4` |
| `asin.c` | `musl-1.2.6/src/math/asin.c` | `9302dd0b2f302f7b7decce82e737ed250bae1bcc65c19eaf3d7ec19010892e63` |
| `atan.c` | `musl-1.2.6/src/math/atan.c` | `1cffb67a65456ae0bc5f07a94df04a4f18ebc1ac0bffe3219250c4e0555ee01d` |
| `atan2.c` | `musl-1.2.6/src/math/atan2.c` | `a5f94b09b10b4e72bb15d94ae403c9dfd27d7ad881ecd729000004429acfca63` |
| `cos.c` | `musl-1.2.6/src/math/cos.c` | `3a74e054057d636fa494bdd76a53a40db5cee618264f6ab31cb0538ba63c6bda` |
| `exp.c` | `musl-1.2.6/src/math/exp.c` | `7db56f21ca9b8915d36dd5099b707aafeb6a736eae798e19b76b074764e75f34` |
| `exp_data.c` | `musl-1.2.6/src/math/exp_data.c` | `c55dff64e369fe816cd8ce367064989bb119f85783599680d1a329031c660689` |
| `exp_data.h` | `musl-1.2.6/src/math/exp_data.h` | `df77fca837edd02b260dd09a2914202775909ae67a059218ae38cfab104e6d16` |
| `floor.c` | `musl-1.2.6/src/math/floor.c` | `b9ccb9363719a84be218d60c56717f4fb0234e170c305e36ce21c30e1f42f8e1` |
| `hypot.c` | `musl-1.2.6/src/math/hypot.c` | `a5532b3328310bb3ac9f7cd9074fd26c5fe7288c719c907c5c03a615442f9e7e` |
| `log1p.c` | `musl-1.2.6/src/math/log1p.c` | `c76bbf714cd456a9f0de6e2c94853c27e7865581a2edfdef6d1f861739bbcb46` |
| `scalbn.c` | `musl-1.2.6/src/math/scalbn.c` | `a2e766283ed30c2b30c71e01dbdabef58faf92cc9aa84a01c1ce1069b6625696` |
| `sin.c` | `musl-1.2.6/src/math/sin.c` | `24e53a9d85f196f66919cc19247be5480bb607ef38844b1a24bc47c4fe4974ef` |
| `tan.c` | `musl-1.2.6/src/math/tan.c` | `422d411bac962a1077ae394d14e54313012a6faa3476c20b2a66d3fb3f7a923f` |

musl's `tanh.c` and `expm1.c` were copied first (commit `d597907`) and removed again: the reference
computed tanh with NumPy's own function, not the C library's, and the port now uses a port of that
(`../np_tanh.c`; PLAN.md decision 17).
