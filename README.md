# LightSpot

A professional, **100% offline** Android photo editor combining workflows from **Lightroom** and **Snapseed**, powered by a custom C++20 linear-light RGBA32F editing engine (`:engine`) with Jetpack Compose UI (`:app`) tailored for **mobile, tablets, and Googlebooks**.

No cloud required, no accounts, no subscriptions, and full non-destructive editing for **JPEG, PNG, WebP, HEIC, and camera RAW (DNG, CR2, NEF, ARW, RW2, …)**.

<p align="center">
  <img src="docs/screenshots/mobile-editor.png" width="240" alt="Mobile editor">
  <img src="docs/screenshots/desktop-editor.png" width="600" alt="Desktop studio editor">
</p>

## Features

- **Non-destructive editing stack**: every adjustment and look is stored as versioned JSON (`schemaVersion: 1`) — source pixels are never overwritten.
- **Lightroom-style develop tools**: Exposure, Brightness, Tone (Contrast, Highlights, Shadows, Whites, Blacks), Parametric & Point Curves, White Balance, HSL Color Mixer, Color Grading wheels, Calibration, Dehaze, Texture, Clarity, Detail/Sharpening, Lens Corrections.
- **Snapseed-style creative tools**: Ambiance, Structure, Tonal Contrast, HDR Scape, Drama, Glamour Glow, Halation, Vignette, Grain, Grainy Film, Vintage, Retrolux, Grunge, Noir, Black & White, Lens Blur, Frame, Perspective, Expand, Heal, Red-Eye.
- **85+ Film & Camera Looks**: original approximations grouped by brand (Kodak, Fujifilm, Nikon, Hasselblad, Canon, Sony, Leica, Ilford, Polaroid, CineStill, Lomography, Agfa) plus 17 general LightSpot looks, each with a live strength slider.
- **RAW development**: vendored LibRaw 0.21.4 + custom float Bayer pipeline (black/white level, temperature/tint WB, highlight handling, Malvar-He-Cutler demosaic, camera color matrix).
- **Real-time preview & GPU acceleration**: latest-wins render coalescing with a fast interactive drag proxy and sharp settle pass, plus Vulkan compute (`GpuMode.AUTO`) for per-pixel operations with automatic CPU fallback.
- **Layers / Edit stack**: view, bypass (eye toggle), delete, tap-to-edit, and **drag-to-reorder** layers vertically with an anchored `Original` base layer.
- **Adaptive pro layouts**:
  - **Mobile (`< 600 dp`)**: Snapseed-style fixed-preview editor (`LOOKS` / `TOOLS` / `EXPORT`) with bottom sheets and hold-to-compare.
  - **Tablets & Googlebooks (`>= 600 dp`)**: calibrated Capture One / DaVinci Resolve-style darkroom studio with a matte viewport, persistent **RGB + Luma Histogram**, separated **Adjustments Panel** + **Tools Panel**, centered utility dialogs, bottom status strip, and keyboard shortcuts (`⌘Z`, `⌘⇧Z`, `⌘E`, `\`, `0`).
- **Tiled full-resolution export**: bounded-memory streaming export to `Pictures/LightSpot` as **JPEG** or **PNG**, with **sRGB** or **Display P3** ICC profile embedding, EXIF/XMP/IPTC preservation, and optional GPS location stripping.

## Mobile Screenshots

| Home gallery | Editor (Tools) | Active tool (Black & White) |
|---|---|---|
| <img src="docs/screenshots/mobile-home.png" width="220" alt="Mobile home gallery"> | <img src="docs/screenshots/mobile-editor.png" width="220" alt="Mobile editor with fixed preview and custom tool icons"> | <img src="docs/screenshots/mobile-tool.png" width="220" alt="Mobile active tool with precision slider"> |

| Live histogram | Looks | Layers | Export |
|---|---|---|---|
| <img src="docs/screenshots/mobile-histogram.png" width="180" alt="Mobile live histogram overlay"> | <img src="docs/screenshots/mobile-looks.png" width="180" alt="Mobile looks browser"> | <img src="docs/screenshots/mobile-layers.png" width="180" alt="Mobile layers bottom sheet"> | <img src="docs/screenshots/mobile-export.png" width="180" alt="Mobile export bottom sheet"> |

## Tablet & Googlebook Screenshots

**Home gallery (editorial 4:5 darkroom cards)**

<img src="docs/screenshots/desktop-home.png" width="840" alt="Desktop home gallery">

**Studio editor (Histogram, Adjustments panel, separated Tools rail, status strip)**

<img src="docs/screenshots/desktop-editor.png" width="840" alt="Desktop studio editor">

**Multi-slider tool (Parametric Curve with precision bipolar sliders)**

<img src="docs/screenshots/desktop-tone.png" width="840" alt="Desktop parametric curve tool">

**Before / After compare**

<img src="docs/screenshots/desktop-compare.png" width="840" alt="Desktop before and after compare">

**Looks browser (85+ film & camera looks grouped by brand)**

<img src="docs/screenshots/desktop-looks.png" width="840" alt="Desktop looks browser">

**Layers panel (drag-to-reorder non-destructive stack)**

<img src="docs/screenshots/desktop-layers.png" width="840" alt="Desktop layers panel">

**Export dialog (File / Output / Metadata sections)**

<img src="docs/screenshots/desktop-export.png" width="840" alt="Desktop export dialog">

## Getting started

Requirements: Android Studio (latest stable), JDK 11+, Android SDK 37, NDK 27+, and CMake 3.22.1.

```sh
./gradlew :app:installDebug
```

To build without OpenCV (reduces AAR size substantially):

```sh
./gradlew :app:assembleDebug -Plightspot.opencv=false
```

More detail in [docs/getting-started.md](docs/getting-started.md).

## Documentation

| Doc | Contents |
|---|---|
| [Getting started](docs/getting-started.md) | Requirements, building `:app` and `:engine`, optional flags, running tests |
| [Architecture](docs/architecture.md) | Module layout, C++20 rendering pipeline, real-time preview coalescing, adaptive UI |
| [Features](docs/features.md) | Complete tool list, RAW pipeline, looks, metadata/ICC, export, keyboard shortcuts |
| [Releasing](docs/releasing.md) | Signing secrets, tagging a release, what the workflow publishes |
| [Contributing](docs/contributing.md) | Conventions, adding engine operations & icons, verification checks |

## Tech stack

Kotlin · Jetpack Compose (Material 3) · C++20 (`:engine`) · JNI · Vulkan Compute · LibRaw 0.21.4 · libpng 1.6.47 · libjpeg-turbo 3.1.0 · OpenCV 4.13 (optional).

## Continuous integration

Every push and pull request runs host C++20 engine tests, Android unit tests, lint and a debug build via
[GitHub Actions](.github/workflows/ci.yml). No secrets are needed. Pushing a `v*` tag builds a signed release APK/AAB
and publishes it to GitHub Releases ([how](docs/releasing.md)).

## License

No license file has been added to the repository yet. See `engine/third_party/NOTICES.md` for vendored native library notices. Camera and film look names describe original approximations and are not affiliated with or endorsed by their respective manufacturers.
