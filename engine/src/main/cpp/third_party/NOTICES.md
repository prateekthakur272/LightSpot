# Third-party notices

## LibRaw 0.21.4

* Upstream: https://github.com/LibRaw/LibRaw (release tag 0.21.4)
* Archive: `https://github.com/LibRaw/LibRaw/archive/refs/tags/0.21.4.tar.gz`
  SHA-256 `8baeb5253c746441fadad62e9c5c43ff4e414e41b0c45d6dcabccb542b2dff4b`
  (computed on download; compare against the upstream release before shipping)
* Licence: dual, LGPL-2.1 or CDDL-1.0. **This project uses it under LGPL-2.1.** Texts are in
  `LibRaw/LICENSE.LGPL` and `LibRaw/LICENSE.CDDL`; upstream copyright and bundled-code notices
  (dcraw, DCB/FBDD, X3F, Adobe DNG SDK pieces) are in `LibRaw/COPYRIGHT`.
* Copy in tree: `libraw/`, `src/`, `internal/` plus the licence files. Removed: `src/integration/`
  (RawSpeed / DNG SDK glue, needs external libraries) and `src/Makefile`.
* Modifications: none.
* Build: `cmake/libraw.cmake` (upstream ships no CMake build). Static linking is permitted by the
  LGPL provided recipients can relink: keep the object files or sources available, and ship this notice.
* GPL demosaic packs and the RawSpeed/DNG SDK glue are deliberately **not** included.

## libpng 1.6.47

* Upstream: https://github.com/pnggroup/libpng (archive `libpng-1.6.47.tar.gz`)
  SHA-256 `084115c62fe023e3d88cd78764a4d8e89763985ee4b4a085825f7a00d85eafbb`
* Licence: libpng licence (permissive); text in `libpng/LICENSE`.
* Copy in tree: the core `png*.c` / `png*.h` and `pnglibconf.h.prebuilt`. Removed: tests, build scripts, the
  platform-specific `arm/` `intel/` ... optimizations (the portable C code is used).
* Build: `cmake/libpng.cmake` (needs zlib, which the NDK provides). Modifications: none.

## libjpeg-turbo 3.1.0

* Upstream: https://github.com/libjpeg-turbo/libjpeg-turbo (release `3.1.0`)
  SHA-256 `9564c72b1dfd1d6fe6274c5f95a8d989b59854575d4bbee44ade7bc17aa9bc93`
* Licences: IJG, Modified (3-clause) BSD and zlib; texts in `libjpeg-turbo/LICENSE.md` and `README.ijg`.
  The binary distribution must reproduce the IJG notice ("this software is based in part on the work of the
  Independent JPEG Group").
* Copy in tree: `src/` (library only), `simd/arm` (NEON, used on arm64), `cmakescripts`, `CMakeLists.txt` (not used).
  Removed: tests, docs, Java, fuzzers, TurboJPEG, x86/MIPS/PowerPC SIMD.
* Build: `cmake/libjpeg.cmake` (upstream's CMake refuses `add_subdirectory`, so the source lists are mirrored).
  NEON on arm64-v8a, plain C elsewhere. Modifications: none.

## Used from the host when vendoring is off

On a desktop host `LIGHTSPOT_VENDOR_CODECS=AUTO` prefers system libpng/libjpeg/zlib and falls back to the copies
above; Android always uses the copies above (zlib comes from the NDK).
