# LightSpot editing engine

Platform-independent C++20 image engine for the LightSpot Android photo editor.
No Android, Compose or Room dependencies; builds and tests on a desktop host.
Design follows `photo-editor-architecture.md` / `photo-editor-tech-stack.md`.

## Layout

| Module      | Responsibility |
|-------------|----------------|
| `base/`     | `Result`/`Status`, JSON (sorted keys, so serialization is canonical), hashing, cancellation, row-parallel loop |
| `image/`    | `Image`: RGBA8 / RGBA32F buffer with explicit stride, colour space, alpha mode, EXIF orientation. Immutable once shared as `ImagePtr`. |
| `color/`    | sRGB transfer functions, sRGB/Display P3 conversion to and from the working format, histogram |
| `geometry/` | anti-aliased resize (also straight from 8-bit sources), lossless rotate/flip (EXIF 1-8), integer crop, straighten with auto-zoom |
| `filters/`  | exposure, white balance, tone, saturation/vibrance, curves, HSL (8 bands), sharpen, clarity, denoise, vignette, grain, shared Gaussian-approx blur |
| `masking/`  | linear, radial, brush, luminance and colour-range masks, combinable (add/subtract/intersect) |
| `graph/`    | `EditDocument` (versioned JSON), operation registry, `Renderer` with chained cache keys, `RenderCache` (LRU, byte budget), `EditHistory` (undo/redo), presets |
| `image-io/` | PPM always; PNG (libpng) and JPEG (libjpeg) when found, with EXIF orientation read; `RowSink` and atomic streaming file encoders |
| `raw/`      | RAW decoding via LibRaw, float development (white balance, highlights, Malvar-He-Cutler demosaic, camera colour), `RawSource` |
| `graph/source.h` | `ImageSource`: where pixels come from (raster image or RAW), loadable by region or scaled |
| `third_party/` | vendored LibRaw 0.21.4 (LGPL-2.1 option), see `third_party/NOTICES.md` |
| `graph/tiled_export.cpp` | band-wise full-resolution export in bounded memory (see below) |
| `platform/`, `gpu/` | build capabilities (`buildInfoJson()`: codecs, RAW, OpenCV), Vulkan probe |
| `engine.cpp` | the JNI bridge: calls `Renderer`/`Image` directly (no C API in between); errors become `LightSpotException` |
| `tests/`    | dependency-free test runner (142 tests) |

## Model

* **Working format**: RGBA32F, linear-light sRGB primaries. Everything between decode and
  display stays float; there is no 8-bit quantization between operations.
* **Edit document**: ordered list of `{id, type, version, parameters, enabled}`. Pixels are never
  stored. Unknown operations survive load/save and are skipped (with a warning) at render time.
* **Rendering**: `Renderer::render(source, doc, {maxDimension, useCache, cancel})`.
  Parameters are normalized (clamped, defaults filled) before hashing, so a node's cache key is
  `hash(source uid, proxy size, upstream key, type, version, canonical params)`.
  Editing node N re-runs only N..end; identity and disabled nodes cost nothing.
  Preview and export run the same code; export passes `maxDimension = 0, useCache = false`.
* **Boundary**: JSON in, opaque `jlong` handles out (`engine.cpp`). Engine code returns errors as values
  (`Result`/`Status`); the JNI layer turns them into `LightSpotException` and never lets C++ exceptions escape.

## RAW

`openRaw(bytes)` / `openRawFile(path)` return a `RawSource`, which plugs
into the same `render()` and `exportTiled()` as a bitmap. `info()` gives camera make/model/lens, exposure data,
CFA, black/white level and the as-shot temperature and tint for the sliders.

Pipeline, all in 32-bit float, nothing quantized on the way:

    LibRaw decode -> active-area mosaic (kept as uint16, 2 B/px)
      -> per-position black level / white level -> white-balance multipliers
      -> highlight clipping -> demosaic -> camera RGB -> linear sRGB -> exposure -> edit graph

* **Division of labour**: LibRaw understands the file formats and metadata; for ordinary 3-colour Bayer sensors
  (nearly every camera and phone DNG) *our* code develops the mosaic. That keeps white balance a parameter instead
  of a decode (changing it never re-decodes), avoids 16-bit clipping, and lets any region be developed on demand,
  so RAW exports are tiled and memory-bounded like everything else. Fuji X-Trans, Foveon, 4-colour and
  already-demosaiced files go through LibRaw's own pipeline with the camera white balance
  (`info.processedByLibRaw`); only `exposure` is adjustable there.
* **`raw-develop` operation** (a *source* operation: it configures how the source is read, never runs as a pixel
  stage, and is ignored with a warning for non-RAW images): `whiteBalance` `asShot|custom`, `temperature` 2000-25000 K,
  `tint` -150..150, `exposure` -5..5 EV, `highlights` `clip|keep`, `baselineExposure` (apply the DNG tag).
  Its parameters are part of the cache key: changing them re-develops and re-runs the nodes after it; changing any
  later node re-uses the developed base.
* **White balance** for a custom temperature: the illuminant is a black body (Kim et al. fit); its sRGB coordinates
  are pushed through the inverse of the camera matrix to get the camera's neutral, and the multipliers are the
  inverse (G = 1). Tint scales red and blue against green. `estimateAsShot` inverts this, so the sliders start at
  the camera's own setting and "custom at the as-shot temperature" equals "as shot".
* **Highlights**: every channel is clipped at the weakest channel's saturation, so blown areas go white instead of
  pink. `keep` leaves the colour cast for manual recovery. There is no highlight *reconstruction* yet.
* **Demosaic**: Malvar-He-Cutler gradient-corrected interpolation (5x5), exact on any region. Previews that are at
  least 2x smaller than the sensor use 2x2 binning instead (faster, no interpolation artefacts), so a very small
  preview and the export differ slightly in fine detail, not in colour.
* **Orientation**: the camera's rotation is mapped to EXIF and applied by the renderer like any image.

Verification: develop math is tested directly on synthetic mosaics for all four CFA layouts, odd sizes, regions
equal to crops of the whole (bit-exact), highlights, exposure, WB direction and the temperature round trip. End to
end, a generator writes real DNG files (no camera samples are shipped) with a *deliberately non-sRGB camera matrix*
and a non-daylight illuminant; our develop is compared against LibRaw's own pipeline on the same file (patch colours
agree within 4%), and breaking the matrix or the demosaic's red/blue handling makes the tests fail.
**No real camera files have been tested** (none were available); quirks of specific bodies - unusual black-level
patterns, vendor compression - are covered only by LibRaw itself.

Building: `LIGHTSPOT_WITH_RAW` = `AUTO` (default; on when `third_party/LibRaw` exists), `ON`, `OFF`.
`cmake/libraw.cmake` builds the vendored sources (~20 s), using zlib and libjpeg when present (deflate/lossy DNG).
Cross-compiled for Android arm64 with NDK 27 (engine + LibRaw build cleanly; not run on a device).

## Tiled export

`Renderer::exportTiled(source, doc, sink, {memoryBudgetBytes, outputSpace, cancel, progress})` renders at full
resolution in horizontal bands and streams them to a `RowSink` (in-memory image, or a PPM/PNG/JPEG file written
through `<path>.part` and renamed into place, so a failed or cancelled export never damages an existing file).
JNI: `NativeLib.exportFile`.

How it works: the edit is compiled into stages. For each output band the planner walks the stages backwards to
find the region each one must read, then loads only that region of the source and runs the stages forwards.

* **Per-pixel operations** need nothing. **Position/scale-dependent ones** (vignette, grain, masks, blur radii)
  receive a `Frame` saying where the tile sits in the whole image, so a tile renders exactly like the same rows of
  a whole-image render.
* **Neighbourhood operations** (sharpen, clarity, denoise, and `local` nodes that contain them) declare a `halo`:
  the extra pixels they need around the band. It is exact (3x the box radius of the Gaussian approximation), not
  a heuristic, so the output does not depend on the band height.
* **Geometry** (EXIF orientation, `orientation`, `crop`, `straighten`) declares how output regions map back to
  input regions, so a band of a rotated image reads a column strip of the source.
* **Band height** is the largest power-of-two that fits `memoryBudgetBytes` (estimate = largest stage region x 16 B
  x 3 live images). If nothing fits because the blur margins alone exceed the budget, it picks the band height
  that best trades memory against halo recomputation, reports `overBudget` and adds a warning; it does not fail.
* An operation with `tileable = false` makes the exporter fall back to whole-image rendering (`usedFallback`).

Guarantees checked by tests: tiled output equals whole-image output (within 1/255) for every operation, geometry
order, EXIF orientation 1-8, local adjustments with brush/radial/luminance masks, and band heights from 7 rows up;
the estimate is a true upper bound on live image memory (`Image::peakLiveBytes()`); no images leak. Deliberately
breaking a halo, a frame offset or a rect margin makes those tests fail.

Measured (48 MP source, Apple-silicon laptop, exact live image memory above the 183 MB source):

| edit | whole-image | tiled (256 MB budget) |
|------|-------------|-----------------------|
| 6 ops incl. sharpen, vignette, 2 deg straighten, to JPEG | 1648 MB, 1.8 s | 232 MB, 2.2 s |
| + clarity and denoise (margins of ~450 px) | 1648 MB, 2.9 s | 642 MB (over budget), 4.6 s |

macOS `ru_maxrss` overstates both because freed large blocks stay resident; use `Image::peakLiveBytes()`.

## Operations (`type`, parameters, range, default)

| type | parameters |
|------|------------|
| `exposure` | `ev` -5..5 (0) |
| `white-balance` | `temperature` 2500..25000 K (6500 = neutral; the scene illuminant being corrected), `tint` -150..150 (0, + = magenta) |
| `tone` | `contrast`, `highlights`, `shadows`, `whites`, `blacks`, each -100..100 (0) |
| `color` | `saturation`, `vibrance`, each -100..100 (0) |
| `curve` | `master`, `red`, `green`, `blue`: `[[x,y],...]` in 0..1, monotone cubic, applied in sRGB-encoded space |
| `orientation` | `quarterTurns` (clockwise, integer), `flipH`, `flipV` |
| `crop` | `x`, `y`, `width`, `height` normalized to the *current* image |
| `straighten` | `angle` -45..45 degrees clockwise; auto-zooms so no empty corners appear |
| `hsl` | `<band>Hue`, `<band>Sat`, `<band>Lum` for red, orange, yellow, green, aqua, blue, purple, magenta; each -100..100. Hue +-30 degrees, saturation 0..2x, luminance +-0.25. Neutrals are never touched. |
| `sharpen` | `amount` 0..150, `radius` 0.3..5, `threshold` 0..100 (noise gate) |
| `clarity` | `amount` -100..100, midtone-weighted local contrast |
| `denoise` | `luminance`, `color` 0..100, edge-preserving; colour is only smoothed where luma is flat |
| `vignette` | `amount` -100..100, `midpoint`, `feather` 0..100, `roundness` -100..100 |
| `grain` | `amount` 0..100, `size` 0..100, `seed`; deterministic luminance grain |
| `raw-develop` | RAW sources only, see the RAW section |
| `local` | `mask` (components, below), `invert`, `amount` 0..100, `operations: [{type, parameters}]` (any non-geometry op, max 16). The nested chain is rendered, then blended in through the mask. |

### Snapseed-style tools

| Snapseed tool | Engine operation | Parameters |
|---|---|---|
| Tune Image (brightness, contrast, saturation, ambiance, highlights, shadows, warmth) | `brightness`, `tone`, `color`, `ambiance`, `white-balance` | `brightness.amount`, `ambiance.amount` -100..100 |
| Details: Structure / Sharpening | `structure`, `sharpen` | `structure.amount` -100..100 |
| Curves, White Balance | `curve`, `white-balance` | |
| Crop, Rotate | `crop`, `orientation`, `straighten` | |
| Perspective | `perspective` | `vertical`, `horizontal` -100..100 (about 30 deg), `rotate` -45..45, `scale` 50..150. Zooms so no empty corners show. |
| Expand | `expand` | `left`,`top`,`right`,`bottom` 0..1 of width/height, `fill` `smart` (mirrored, progressively blurred) `mirror` `color` + `r`,`g`,`b` |
| Selective, Brush | `local` | masks: `radial`/`linear`/`brush`/`luminance`/`color`, any adjustment nested |
| Healing | `heal` | `spots:[{x,y,radius,sx?,sy?}]`, automatic source if `sx`/`sy` are omitted; colour-matched, feathered clone (max 64 spots) |
| Vignette | `vignette` | |
| Lens Blur | `lens-blur` | `mode` `radial`/`linear`, `cx`,`cy`,`rx`,`ry`,`angle`, `strength`, `transition`, `vignette` |
| Glamour Glow | `glamour-glow` | `glow` 0..100, `saturation`, `warmth` |
| Tonal Contrast | `tonal-contrast` | `high`,`mid`,`low` -100..100 |
| HDR Scape | `hdr-scape` | `strength` 0..100, `saturation`, `shadows` |
| Drama | `drama` | `amount` 0..100, `saturation` |
| Grunge | `grunge` | `texture`, `contrast`, `saturation`, `seed` |
| Grainy Film | `grainy-film` | `grain`, `size`, `fade`, `contrast`, `seed` |
| Vintage | `vintage` | `fade`, `warmth`, `saturation`, `vignette` |
| Retrolux | `retrolux` | `leak`, `leakAngle`, `scratches`, `contrast`, `saturation`, `grain`, `seed` |
| Noir | `noir` | `strength`, `wash`, `grain`, `vignette`, `seed` |
| Black & White | `black-white` | `filter` neutral/red/orange/yellow/green/blue, `contrast`, `brightness`, `toning` |
| Frames | `frame` | `style` solid/rounded/double/polaroid, `width` 0..30 (% of short edge), `r`,`g`,`b` |
| Looks | `builtinLooks()` / `looksJson()` / `applyPreset()` | 17 presets, applied at any strength |

All of these are pure functions of the working image, deterministic for a given `seed`, relative to the long edge, and
share the registry's caching and identity-skipping. Everything except `perspective`, `expand` and `heal` is tileable:
neighbourhood ones declare exact halos, and tests check tiled export equals whole-image rendering.
`perspective`, `expand` and `heal` are `tileable = false` (exported by whole-image rendering) and, like geometry, cannot
be part of a preset or a `local` adjustment. `operationsJson()` lists every operation with its defaults.

**Not implemented** (need something other than a pixel filter): *Text* (font rendering), *Double Exposure* (a second
image as input), *Face Enhance* and *Head Pose* (face detection/ML). Snapseed's exact algorithms are not public: these
are our own implementations of each tool's behaviour, so results resemble but do not match Snapseed pixel for pixel.
Expand's "smart" fill is mirror-and-blur, not content-aware synthesis; Healing is a colour-matched clone, not inpainting.

**Spatial radii are relative to the long edge** (reference 1000 px), so preview and export look the same.
A consequence: on an image only a few hundred pixels wide the radii fall below one pixel and sharpen /
denoise do nothing, which is the correct behaviour at that scale.

**Masks** are arrays of components `{type, mode: add|subtract|intersect, invert, ...}`, coordinates normalized
to the image, sizes as fractions of the long edge:
`linear {x0,y0,x1,y1}` (full effect at 0 -> none at 1), `radial {cx,cy,rx,ry,angle,feather}`,
`brush {strokes:[{points,radius,hardness,flow,erase}]}`, `luminance {min,max,feather}`,
`color {hue,range,minSat,feather}`. An empty mask means the whole image. Geometry placed *after* a
`local` node moves the mask with the pixels. Limits: 32 components, 256 strokes, 20 000 points per stroke,
and a total brush-work budget as a guard against hostile documents.

**Presets** (`graph/preset.h`): a named list of adjustment operations. `applyPreset(doc, preset, amount)`
replaces same-type operations (keeping their ids) or appends; `amount` 0..1 interpolates every number from
its neutral default and slides curves towards the identity line. Geometry and `local` are rejected.

Out-of-range values are clamped, non-finite values fall back to the default, non-object
`parameters` are an error.

## Build and test

```sh
cmake -S engine/src/main/cpp -B /tmp/lightspot-build -DCMAKE_BUILD_TYPE=Release   # add -DCMAKE_PREFIX_PATH=/opt/homebrew on macOS/Homebrew
cmake --build /tmp/lightspot-build -j
/tmp/lightspot-build/tests/lightspot_tests [name-filter]
```

`LIGHTSPOT_WITH_PNG` / `LIGHTSPOT_WITH_JPEG` = `AUTO` (default), `ON` (required) or `OFF`.
On Android, Gradle builds this same `CMakeLists.txt` (the `engine` module's `externalNativeBuild`) for every ABI: it
produces the static library `lightspot_engine` and the shared library `libengine.so` (`engine.cpp` = JNI glue,
which links the whole engine). Unit tests are skipped there (`LIGHTSPOT_BUILD_TESTS` defaults to OFF on Android) and
run on a host with the commands above. The NDK has no libpng or libjpeg, so on Android PNG/JPEG are off until those
libraries are supplied under `third_party/`; `NativeLib.buildInfo()` reports what a build supports.

Measured on an Apple-silicon laptop, multi-threaded CPU:
12 MP source, 4 basic operations: cold 1600 px preview 70 ms, slider on the last node 13 ms, full-resolution
render 160 ms. 48 MP source, 8 operations including HSL, clarity, sharpen, denoise and a local adjustment:
cold 1600 px preview 144 ms (peak RSS 686 MB), clarity slider 62 ms, local-amount slider 3 ms.
Expect several times slower on mid-range phones; that is the point where NEON and the Vulkan
backend (milestone 6) matter.

## Known limits (deliberate, not yet done)

* **Export memory**: bounded by tiling, but large-radius neighbourhood operations need a margin of about
  `3 x 1.5% x long edge` for clarity (360 px at 8000 px), so a strong clarity or denoise at 48 MP cannot fit a
  256 MB budget (it still uses roughly half the whole-image memory). Removing that needs a two-pass design that
  computes the low-frequency layer once at reduced resolution.
* **Export size**: tiled export is full resolution only; for a smaller export use `render()` with `maxDimension`,
  which already downscales straight from the source.
* **Preview/`render()` still holds whole images** at the preview size (fine at 1600 px). A RAW preview between
  half and full sensor size develops the whole frame in float (768 MB at 48 MP); a 100% zoom view needs a
  region-render API (the sources already support `loadRegion`).
* **Colour management**: sRGB and Display P3 (8-bit in/out, matrix based). Files can only be written as sRGB:
  no ICC profile embedding or parsing (Little CMS) yet, so the file sinks refuse P3. Alpha is carried but only
  straight alpha is accepted.
* **Per-pixel `pow`**: transfer functions are computed exactly; LUT/NEON versions come with profiling.
* **CPU only**: the `OperationDef` is where a GPU implementation will attach.
* **Denoise** is a fast edge-aware smoother, not a wavelet/NLM denoiser. **Brush masks** have no edge-aware
  snapping; subject/sky masks need an on-device model.
* **RAW gaps**: no highlight reconstruction, no raw-domain denoise, no lens correction, no DNG opcodes (gain
  maps, warp), a single colour matrix instead of Adobe's dual-illuminant interpolation and ForwardMatrix, and no
  camera "look": output is scene-linear without a film-like tone curve, so RAWs look flat until a default preset is
  applied (the preset machinery exists). Black-level patterns larger than 2x2 are sampled at their first entries.
  Previews cannot display the sensor-resolution detail that tiled export produces.
* **Untrusted RAW files**: LibRaw is a large C++ parser of attacker-controlled binary formats with a CVE history.
  The wrapper bounds sizes and never crashes in tests (including truncated and byte-flipped files, under
  ASan/UBSan), but on Android decode in a restricted process if the app opens files from untrusted sources.
* **Not implemented**: healing/clone, lens correction, metadata (Exiv2) preservation, histogram-driven auto tools,
  operation-version migrations (only "newer than supported" is detected).
* **Truncated JPEGs** decode as far as the data goes instead of failing.
* Tests use a small built-in runner; swap to GoogleTest once it is vendored.
