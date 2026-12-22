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
| `tests/`    | dependency-free test runner (209 tests) |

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

## Metadata

JPEG sources keep their EXIF (`Image::exif()` / `ImageSource::exif()`). On file export (`ExportOptions::keepMetadata`,
default on) it is embedded in JPEG outputs (APP1) and PNG outputs (`eXIf`), corrected for the edit: orientation reset to
1 (the pixels are already upright), pixel dimensions updated, and the embedded thumbnail removed *including its bytes*
(it would show the unedited picture). `stripLocation` erases the GPS block and its values. EXIF parsing is bounds checked
(tested against truncation and per-byte corruption). Sources: JPEG (APP1), PNG (`eXIf` chunk) and RAW (built from the
camera metadata LibRaw reports: make, model, lens, ISO, shutter, aperture, focal length, date).

XMP (JPEG APP1, PNG iTXt) and IPTC (JPEG APP13) are carried too: XMP gets the same corrections (`tiff:Orientation` = 1, pixel
dimensions, and `xmp:Thumbnails` removed because they preview the unedited picture); IPTC is reduced to its IPTC-NAA
resource (Photoshop thumbnails and other resources are not copied). They can name places, so `stripLocation` drops XMP and
IPTC entirely, not just GPS. PNG output carries XMP but not IPTC.

## Colour profiles

`ExportOptions::outputSpace` = `DisplayP3` writes the wide gamut with an ICC profile embedded (JPEG APP2, PNG `iCCP`);
sRGB output stays untagged (JPEG) or gets an `sRGB` chunk (PNG). PPM cannot carry a profile and refuses P3. The sRGB and
Display P3 profiles are generated in code (`color/icc.cpp`, ICC v2.1 matrix/TRC, about 3 KB); Android's own decoder
reports them as "sRGB" / "Display P3". 
Embedded profiles in *source* files (JPEG APP2, PNG `iCCP`) are read: sRGB is left alone, Display P3 is recognised and
tagged (the pipeline then converts exactly), and any other RGB matrix/TRC profile (Adobe RGB, ProPhoto, Rec.2020, gamma
curves, parametric curves) is converted to sRGB at decode time with out-of-gamut colours clipped. LUT-based, Lab-PCS, gray
and CMYK profiles are not understood and the pixels are taken as sRGB. On a device, an Adobe RGB JPEG converts to exactly the same
8-bit values as Android's own colour-managed decoder.

## Analysis

`suggestAutoEnhance()` returns a conservative "Auto" preset (exposure, tone, vibrance, white balance only for a strong
cast) from percentiles of a 256 px proxy; `detectHorizon()` finds the dominant tilt of near-horizontal/vertical edges
(+-20 deg) and returns the `straighten` angle that levels it, or `found = false` when nothing stands out. Both take a few
milliseconds. Heuristics, not ML: grey-world white balance is wrong for scenes dominated by one colour, and the horizon
needs real straight edges.

## On-device tests

`engine/src/androidTest` runs the JNI layer on a real device (decode/render/export, assets, region render, ICC, EXIF,
auto features, timings). Gradle's `connectedAndroidTest` installs with a flag some vendors forbid; then install the APK
yourself and run `adb shell am instrument -w io.github.prateekthakur272.engine.test/androidx.test.runner.AndroidJUnitRunner`.
Measured on an Adreno 613 phone (optimized debug build, arm64): 12 MP JPEG, tone + clarity + sharpen + vignette:
1600 px preview 590 ms cold / 0 ms cached, full-resolution JPEG export 4.2 s.

### Lightroom-style develop tools

| Lightroom | Operation | Parameters |
|---|---|---|
| Color Grading (shadows / midtones / highlights / global wheels, blending, balance) | `color-grading` | `<range>Hue` 0..360, `<range>Sat` 0..100, `<range>Lum` -100..100 for `shadows`, `midtones`, `highlights`, `global`; `blending` 0..100 (50), `balance` -100..100 |
| Calibration | `calibration` | `redHue/redSat/greenHue/greenSat/blueHue/blueSat` -100..100 (primaries rotate/scale about the grey axis; white stays white), `shadowsTint` |
| Dehaze | `dehaze` | `amount` -100..100: + removes haze (dark-channel prior with a whole-image plane and atmospheric light), - adds it |
| Lens Corrections | `lens-correction` | `distortion` -100..100 (+ corrects barrel), `scale` 50..150, `caRed`/`caBlue` (lateral chromatic aberration), `vignette` -100..100, `defringePurple`/`defringeGreen` 0..100. Resamples, so whole-image only (never tiled) |
| Detail: Sharpening | `detail` | `amount` 0..150, `radius` 0.5..3, `detail` 0..100 (halo suppression vs fine detail), `masking` 0..100 (edge mask) |
| Texture | `texture` | `amount` -100..100 (mid-frequency, spares strong edges) |
| Tone Curve: Parametric | `parametric-curve` | `highlights/lights/darks/shadows` -100..100, `shadowSplit/midSplit/highlightSplit` |
| Color Mixer (HSL), Tone Curve (point), Temp/Tint, Vibrance, Masking (linear, radial, brush, luminance and colour range) | `hsl`, `curve`, `white-balance`, `color`, `local` | as above; every tool above also works inside `local` unless it is whole-image |
| Auto (Tone / White Balance / Color / Dehaze buttons) | `suggestAutoEnhance(image, AutoOptions)` / Kotlin `autoEnhanceJson(setOf(AutoAdjust...))` | see below |

Not included, because they need data or models this project does not have: lens *profiles* (there is no lens database: use the
manual `lens-correction` values, or fill them from a lens database such as Lensfun in the app), Upright (automatic perspective),
AI masks (subject, sky, people), generative remove, denoise by AI, camera profiles. These are Lightroom-*style* tools:
the algorithms are our own and will not match Adobe's output.

**Auto adjust** (`analysis/analysis.h`): exposure and tone from percentiles; **white balance** from the median chromaticity of
the unclipped, not-very-colourful pixels (so coloured objects cannot drag the estimate), mapped to the temperature / tint that
best expresses it and applied at 70% (grey-world is wrong for scenes without neutrals, so it needs enough candidates, a clear
cast and a good fit; a sunset gets none); **dehaze** only when the picture is veiled (bright dark channel *and* lifted blacks
*and* a compressed range, since neutral greys alone also have a bright dark channel); vibrance from mean saturation. Each category
can be switched off to give separate "auto tone", "auto white balance" and "auto dehaze" buttons. Heuristics, not ML.

## Low-pass planes (large-radius operations)

A Gaussian with sigma = 1.5-3.5% of the long edge (clarity, ambiance, tonal contrast, glow, drama, lens blur, HDR's coarse
scale; dehaze's dark channel) reaches hundreds of pixels, which made tiled export either recompute huge margins or blow the memory budget. These
operations now read their low-frequency layer from a **plane** (`image/lowpass.h`): the image's encoded luma (or RGB) is
block-averaged by `factor = max(1, sigma/2)`, blurred at that reduced size and bilinearly sampled back. For sigma < 4 px
the factor is 1 and the plane *is* the ordinary full-resolution blur; for real radii it differs from a true Gaussian by at
most 0.0056 (about 1.4/255) on a smooth test scene, in a layer whose output is scaled by <= 1.3.

* **Whole render**: the operation builds the plane from its own input (the whole image).
* **Tiled export**: `OperationDef::planes` declares what an operation needs; before the final pass the exporter streams the
  image through the stages *before* it, in tiles, accumulating block sums (memory = one tile + the small plane), so
  the tiles then need no margin (`halo = 0`) and nothing is processed twice. A `local` stage's nested operations are handled
  one at a time, with the nested chain before them re-run as extra stages. `ExportStats::planePasses` counts the passes
  (each re-runs the stages before it, so a chain of N such operations costs up to N extra partial passes of the pipeline).
* **`renderRegion`** builds the planes once per edit (one streaming pass over the whole image) and caches them
  (`Renderer::cachedPlaneSets()`), so panning a 100% view reuses them; the first region request after changing an operation
  that has planes costs that pass.
* Tests check tiled == whole for every plane operation with several tile shapes (incl. rotated sources and nested `local`),
  region == full render, builder independence of how the image is cut, and the plane's accuracy.

## GPU (Vulkan)

`RenderOptions::gpu` (`Off` default, `Auto`, `Always`; Kotlin `render(gpu = GpuMode.AUTO)`) runs *per-pixel* operations on a
Vulkan compute device for interactive preview. Kernels (`gpu/shaders/pointwise.comp`, one shader with an opcode, SPIR-V
embedded as `gpu/pointwise_spv.inc`, regenerate with `gpu/shaders/build.sh` using the NDK's `glslc`): exposure, white balance,
tone, parametric curve, color, curves, brightness, vignette, black & white. The CPU prepares every parameter and lookup table (the same code
the CPU path uses), the shader only does the per-pixel arithmetic. A run of consecutive supported operations is one upload,
one dispatch per operation, one download; anything else, and every failure or missing Vulkan, falls back to the CPU
(reported in `RenderResult.warnings`/`gpuOperations`). `Auto` uses `gpuWorthIt()`: a run must contain enough heavy work to
pay for moving the image. **Exports always use the CPU**, which stays the reference.

* **Accuracy**: GPU `pow`/`exp` are not bit-identical to the CPU's. On an Adreno 613 each kernel and an 8-operation chain
  match the CPU render to within 1 level of 8-bit (mean difference ~1e-4).
* **Speed** (Adreno 613 phone, 12 MP source, per-pixel operations only, median of 9; the device is noisy run to run):

| per-pixel operations | CPU 1280 px | GPU 1280 px | CPU 2400 px | GPU 2400 px |
|---|---|---|---|---|
| 1 (exposure) | 14-18 ms | 31-35 ms | 53-75 ms | 137-169 ms |
| 4 (+ white balance, tone, color) | 112-158 ms | 51-101 ms | 719 ms | 201-251 ms |
| 8 (+ curve, brightness, vignette, B&W) | 311-400 ms | 69-120 ms | 1310-1490 ms | 273-311 ms |

  So the GPU is worthwhile for heavy runs (3.6-5.4x at 2400 px) and slower for a lone multiply; the transfer is ~30 ms per
  megapixel. Not done: blur-based operations, 3D LUT, HSL, grain and the filters built from them on the GPU (they run on the
  CPU between GPU runs), and keeping the image on the GPU across a run of mixed operations.

## Camera and film looks

`graph/camera_looks.cpp` holds 85 looks in the style of well-known film stocks, in-camera picture controls and renderings, grouped by
`Preset::brand` (`LightSpotCatalog.looksByBrand()` in Kotlin): **Kodak** (Portra 160/400/800, Ektar 100, Gold 200, ColorPlus 200,
Ultramax 400, Kodachrome 64, Ektachrome E100, Tri-X 400 and 1600, T-Max 100, Vision3 500T/250D, Aerochrome), **Fujifilm** (Velvia
50/100, Provia, Astia, Superia 400, Pro 400H, Classic Chrome, Classic Neg., Eterna, Nostalgic Neg., Reala Ace, Acros with yellow
and red filters, Sepia, Instax), **Nikon** Picture Controls (Standard, Neutral, Vivid, Landscape, Portrait, Flat, the
monochromes, and creative controls such as Dream, Pop, Somber), **Hasselblad** (Natural Colour, soft, B&W), **Canon** Picture
Styles, **Sony** Creative Looks, **Leica**, **Ilford** (HP5, Delta 3200, FP4, Pan F, SFX infrared), **Polaroid**, **CineStill**
(800T and 50D with halation), **Lomography** and **Agfa**.

These are *original approximations* of each look's character (contrast curve, colour casts in shadows and highlights, saturation
by hue, grain, halation, vignette), made from the engine's own operations and tuned by eye on real photographs. They are not the
manufacturers' colour science, profiles or LUTs, and are not affiliated with or endorsed by them; the names only say what a look is
modelled on. Every look is an ordinary preset: apply it at any strength, then keep editing, or copy its JSON and change it. Each has
a one-line `description`, and black-and-white looks have `monochrome: true`.

What they needed from the engine: **halation** (`halation`: a coloured glow around bright areas, a whole-image plane so it tiles),
a **channel mixer** (`channel-mixer`: for Aerochrome's false colour and infrared black and white), and **black-white `mix`** (so a
monochrome look's strength fades it back to colour). Applying a preset at partial strength also no longer interpolates *hue angles*
(half of "teal shadows" used to become "yellow-green shadows"). Tests check, for every look: valid operations, every strength
renders cleanly, monochrome looks are neutral and colour looks keep colour, the family orderings that define them (Velvia over
Provia over Classic Chrome, Vivid over Standard over Neutral over Flat, Ektar over Portra, Delta 3200 grainier and harder than
FP4, ...), skin hue preserved by the portrait looks, and tiled export equal to the whole render.

## Real-image checks

`tests/real_image_check.cpp` (target `lightspot_real_check`, not part of the unit tests) runs the engine over real files:
`tests/fetch_real_images.sh <dir>` downloads the public Kodak test set and two CC0 camera RAW files (Canon 5D Mark III DNG,
Panasonic G9 RW2), then `lightspot_real_check <dir>`. For every PNG/JPEG it runs every operation with strong settings (finite,
sane brightness, geometry that must not zoom or fill with black, tiled export equal to the whole render), all looks, Auto, previews
at several sizes, region renders, PNG/JPEG export round trips and a leak check; for RAW it checks the metadata, develop controls,
exposure plausibility, tiled export and region render, and compares the colour with LibRaw's own pipeline. It also sweeps every
operation, look and Auto over 11 odd sizes (1x1 ... 255x3). It builds with the NDK too, so the same check ran on a phone.

Bugs this found that the unit tests had not: `perspective` zoomed ~5x into a corner (the rotation moved the picture's centre);
Auto white balance treated a frame of green leaves as neutral and proposed a +131 magenta tint; Auto exposure pushed a portrait's
bright background from 12% to 30% clipped; Auto crashed on a 1x1 picture; untagged 16-bit PNGs decoded far too bright (libpng
assumes linear light); CMYK JPEGs could not be decoded. Known limits: GoPro `.gpr` is not supported by LibRaw 0.21.4 (reported as an
error), 12-bit JPEG, WebP/GIF/TIFF/BMP/HEIC need decoding by the platform (Android `BitmapFactory`/`ImageDecoder`) and
`LightSpotImage.fromRgba8`. On the test phone a 22 MP RAW renders in 4.6 s and exports in 12.4 s (the plane pass re-develops it).

## Optional dependencies (Android)

`-Plightspot.opencv=false` (Gradle property) drops OpenCV: the release AAR goes from about 64 MB to 5 MB. Nothing in the
engine calls OpenCV yet (it is linked and reported by `buildInfo`). Vulkan is linked and used for the GPU path above.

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
| Double Exposure, textures, light leaks, frames with alpha | `overlay` | `asset` (image id), `blend` normal/multiply/screen/overlay/soft-light/add/difference/lighten/darken, `fit` cover/contain/stretch, `opacity`, `scale`, `offsetX`/`offsetY`, `flipH`; combine with `local` for a masked blend |
| Colour looks from `.cube` files | `lut` | `asset` (LUT id), `amount` 0..100; trilinear, applied in sRGB-encoded space |
| Looks | `builtinLooks()` / `looksJson()` / `applyPreset()` | 17 presets, applied at any strength |

All of these are pure functions of the working image, deterministic for a given `seed`, relative to the long edge, and
share the registry's caching and identity-skipping. Everything except `perspective`, `expand` and `heal` is tileable:
neighbourhood ones declare exact halos, and tests check tiled export equals whole-image rendering.
`perspective`, `expand` and `heal` are `tileable = false` (exported by whole-image rendering) and, like geometry, cannot
be part of a preset or a `local` adjustment. `operationsJson()` lists every operation with its defaults.

Binary data (LUT files, overlay images) is registered once in the `AssetStore` (`graph/assets.h`; JNI
`LightSpotAssets`) and operations refer to it by a content-derived id, which also keeps cache keys correct.

**Not implemented** (need something other than a pixel filter): *Text* (font rendering), *Face Enhance* and *Head Pose* (face detection/ML). Snapseed's exact algorithms are not public: these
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
run on a host with the commands above. The NDK has no libpng or libjpeg, so Android builds the vendored libpng 1.6.47 and libjpeg-turbo 3.1.0
(`LIGHTSPOT_VENDOR_CODECS`, NEON on arm64); `NativeLib.buildInfo()` reports what a build supports.

Measured on an Apple-silicon laptop, multi-threaded CPU:
12 MP source, 4 basic operations: cold 1600 px preview 70 ms, slider on the last node 13 ms, full-resolution
render 160 ms. 48 MP source, 8 operations including HSL, clarity, sharpen, denoise and a local adjustment:
cold 1600 px preview 144 ms (peak RSS 686 MB), clarity slider 62 ms, local-amount slider 3 ms.
Expect several times slower on mid-range phones; that is the point where NEON and the Vulkan
backend (milestone 6) matter.

## Known limits (deliberate, not yet done)

* **Export memory**: bounded by tiling (`rows x cols` tiles; a band is cut into column segments when margins would not
  fit the budget, `ExportStats::tileCols`; the estimate includes the assembled band and is checked against measured peaks).
  Large-radius operations no longer need margins at all, see "Low-pass planes". Operations with a *moderate* radius
  (sharpen, denoise, HDR's fine scale) still do, and cost recomputed margin (`recomputeFactor`).
* **Export size**: `ExportOptions::maxDimension` limits the longest output edge by rendering from a downscaled source
  (memory then scales with the output, not the original). Full-resolution export is tiled.
* **Preview/`render()` still holds whole images** at the preview size (fine at 1600 px). A RAW preview between
  half and full sensor size develops the whole frame in float (768 MB at 48 MP); for a 100% zoom view use
  `Renderer::renderRegion()` (only the needed part of the source is read).
* **Colour management**: sRGB and Display P3 (8-bit in/out, matrix based); files can be written as either, with an
  embedded profile for P3. Input profiles are not parsed (sources are taken as sRGB; no Little CMS). Alpha is carried but only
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


## Threads and memory

**Thread safety.** One `Renderer` (an engine handle) may be used from any number of threads at once: renders, `renderRegion`,
tiled exports, `clearCache`, `trimMemory` and `setCacheBudget` can all run concurrently. The render cache, the region plane cache and
the asset store are internally locked; images are immutable once produced, so results can be shared freely. `EditHistory` is not
internally locked (the Kotlin wrapper synchronizes it). `test_concurrency.cpp` runs eight threads against one engine and compares
every result with the single-threaded one; it is clean under ThreadSanitizer. Cancelling a render from another thread is the
intended way to drop a stale slider position.

**Memory.** The render cache defaults to 256 MiB (`setCacheBudget`). Call `trimMemory` from `onTrimMemory`: light pressure keeps half
of the cache, moderate drops it, critical also drops the 100 % zoom plane cache. Nothing is lost but recomputation time.

## Operation metadata, versions and regression tests

`operationsJson()` (Kotlin: `LightSpotCatalog.operations()`) describes every operation for a UI: label, category and for each
parameter its range, step, default and, for fixed lists, the choices. Ranges are read back from the engine's own normalization, and
a test verifies each advertised range against what the engine clamps to, so the metadata cannot drift from the code.

Saved edits must keep their meaning. Each operation has a `version`; when its output or parameters change in a way users would
notice, raise it and give `OperationDef::migrate` a function that maps old parameters to new ones. The renderer applies it on the
fly, and `migrateDocument()` (Kotlin: `LightSpotCatalog.migrate`) rewrites a stored document. `test_golden.cpp` renders every
operation with strong settings on a fixed scene and compares a colour signature with `tests/golden_ops.inc`: changing an operation
without raising its version fails the test. To accept an intended change:
`LIGHTSPOT_UPDATE_GOLDEN=$PWD/tests/golden_ops.inc build/tests/lightspot_tests golden`.

## Undo / redo

`EditHistory` (Kotlin: `EditHistory`) keeps edit-document snapshots, a few kilobytes each, never pixels. Commits with the same
coalesce key (for example the operation id during a slider drag) merge into one undo step; a commit after an undo drops the redo
branch.

## Sanitizers and fuzzing

`test_fuzz.cpp` mutates PNG/JPEG files (with EXIF, XMP, IPTC and chunked ICC), ICC profiles, `.cube` LUTs, edit documents and presets,
and feeds in deeply nested JSON; nothing may crash or hang. The whole suite is clean under AddressSanitizer + UBSan and the
concurrency tests under ThreadSanitizer: `cmake -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined" ...`.


## Advanced retouching and merging

| Tool | What it does | Notes |
| --- | --- | --- |
| `denoise-nlm` | Non-local-means noise reduction (`luminance`, `detail`, `color`, `search`) | Averages a pixel with look-alike pixels in a (2*search+1)^2 window; keeps edges that a blur would smear. The window is in pixels (noise is per pixel), so it costs about 8x a plain denoise at `search` 3. Tiled exports are exact. |
| `deblur` | Richardson-Lucy deconvolution of a Gaussian blur (`amount`, `radius`, `iterations`, `noise`) | Accelerated update, luminance only (hue preserved). Raises edge steepness about 1.8x on a test blur of 1.5 px with no ringing; `noise` damps grain amplification. Its halo grows with the iterations. |
| `soften-skin` | Guided-filter smoothing mostly on skin tones (`amount`, `radius`, `smoothness`, `keepDetail`, `skinOnly`, `tolerance`) | Edges, eyes and hair stay sharp because the filter follows edges; the skin mask comes from the smoothed colour. No face detection: it relies on colour, so `skinOnly` 0 smooths everything and a local mask limits it. |
| `red-eye` | Desaturates and darkens red pupils inside given circles | The app supplies the eye positions (a tap); automatic eye finding needs a model. |
| `fuseExposures` | Exposure fusion of a bracket of 2 to 9 photos (Mertens), with hand-held alignment | `LightSpotImage.fuseExposures(list)`. No exposure metadata needed. Alignment finds shifts up to about 30 px by median-threshold bitmaps; rotation and parallax are not corrected. |
| `detectBlemishes` | Finds sensor dust and blemishes and returns heal spots | `LightSpotImage.detectBlemishesJson()`: round, isolated, small spots that differ from a calm surrounding; hairs, lines and textured areas are ignored. |

Limits worth knowing: skin softening and red-eye do not find faces or eyes by themselves (that needs a detector model), exposure
fusion does not warp frames (moving subjects can ghost), and deblur undoes only a known Gaussian-like blur, not motion blur.
