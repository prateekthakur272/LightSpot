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
* Build: `engine/cmake/libraw.cmake` (upstream ships no CMake build). Static linking is permitted by the
  LGPL provided recipients can relink: keep the object files or sources available, and ship this notice.
* GPL demosaic packs and the RawSpeed/DNG SDK glue are deliberately **not** included.

## Libraries found on the host, not vendored

libpng, libjpeg(-turbo) and zlib are linked when CMake finds them (PNG/JPEG codecs, and LibRaw's lossy/deflate DNG
support). They are not in the NDK; ship them under `third_party/` with their notices before distributing an Android
build that needs PNG/JPEG export.
