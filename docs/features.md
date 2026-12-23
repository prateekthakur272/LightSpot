# Features

## Home gallery & importing
- **Recent edits grid**: displays non-destructive project thumbnails with `RAW` pill badges and active edit-count badges.
- **Import**: single **`+ Import`** menu with **Library** (Android Photo Picker) and **Files** (system Document Picker) — both support JPEG, PNG, WebP, HEIC, GIF, BMP, and camera RAW files (`.dng`, `.cr2`, `.cr3`, `.nef`, `.arw`, `.rw2`, `.orf`, `.raf`, `.pef`, `.srw`, `.x3f`, …).
- **Persistence**: each project stores metadata, `editJson`, thumbnail, and optional source copy offline in `filesDir/projects/<id>/`.

## Editor workflows

### Mobile (`< 600 dp`)
- **Fixed photo preview**: locked top bar (`54 dp`), bottom deck (`132 dp`), and action bar (`56 dp`) so switching between `LOOKS`, `TOOLS`, and active tools never shifts or resizes the photo.
- **Custom tool icons**: every engine operation has its own dedicated vector icon in `AppIcons`.
- **Active tool mode**: classic Snapseed `✕  [icon] TOOL  ✓` action bar; cancelling restores the pre-tool edit JSON snapshot.
- **Hold-to-compare**: long-press anywhere on the photo (or hold the compare button) for `BEFORE / AFTER`.
- **Smart double-tap zoom**: toggles between `1×` Fit and `2.5×` zoom; pinch-to-zoom up to `5×` with pan.

### Tablets & Googlebooks (`>= 600 dp`)
- **Top workstation bar**: `← Library`, `LIGHTSPOT`, filename, `RAW` badge, resolution + edit count pill, live render status pill (`Ready` / `Rendering…` / `ms • GPU`), grouped **Undo / Redo** capsule, **Reset**, **Compare** toggle, and **Export** button.
- **Adjustments panel**: always-visible RGB + Luma **Histogram** with channel legend dots, active tool sliders (custom bipolar darkroom sliders with center zero tick mark, monospaced signed values, tap value to reset), **Looks** browser, and **Layers** stack.
- **Separated Tools panel**: dedicated vertical rail with **Auto**, **Looks**, and **Layers** (with count badge) pinned at the top, followed by every individual tool with active amber indicator bars.
- **Desktop status strip**: clickable `FIT / ZOOM`, color pipeline readout (`LINEAR RAW • 32F` / `LINEAR sRGB • 32F`), and keyboard shortcut hints.
- **Centered utility dialogs**: Export and Layers open as crisp, symmetric darkroom dialogs instead of wide bottom sheets.

### Googlebook / Desktop keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl/Cmd + Z` | Undo |
| `Ctrl/Cmd + Shift + Z` / `Ctrl/Cmd + Y` | Redo |
| `Ctrl/Cmd + E` | Open Export dialog |
| `\` | Toggle Before/After compare |
| `0` | Reset zoom to Fit |

## Editing tools

| Category | Tools |
|---|---|
| **Auto** | Auto All, Auto Tone, Auto WB, Auto Color, Auto Dehaze, Level Horizon |
| **RAW** | `raw-develop` (as-shot/custom temp & tint, exposure, highlights, baseline exposure) |
| **Light** | `exposure`, `brightness`, `tone`, `parametric-curve` |
| **Color** | `white-balance`, `color`, `hsl`, `color-grading`, `calibration`, `black-white`, `channel-mixer` |
| **Effects** | `dehaze`, `clarity`, `texture`, `structure`, `ambiance`, `vignette`, `grain`, `halation`, `glamour-glow`, `tonal-contrast`, `hdr-scape`, `drama`, `grunge`, `grainy-film`, `vintage`, `retrolux`, `noir`, `lens-blur`, `frame` |
| **Detail** | `detail`, `sharpen`, `denoise`, `denoise-nlm`, `deblur`, `soften-skin` |
| **Optics** | `lens-correction` (distortion, scale, lateral CA, vignette, defringe) |
| **Geometry** | `orientation`, `crop`, `straighten`, `perspective`, `expand` |

## Looks & Presets
85+ camera & film-style looks grouped by brand (**LightSpot**, **Kodak**, **Fujifilm**, **Nikon**, **Hasselblad**, **Canon**, **Sony**, **Leica**, **Ilford**, **Polaroid**, **CineStill**, **Lomography**, **Agfa**) with live **Strength (0–100%)** slider.

## Layers (non-destructive stack)
- Displays each active operation with its icon, step number, and formatted parameter summary (e.g. `ev +0.65 • contrast +20`).
- **Drag handle (`≡`)** reorders layers vertically via drag gesture (no arrow buttons).
- Tap a layer to jump straight into editing it.
- Eye icon toggles bypass; trash icon removes the layer.
- `Original` immutable base layer anchored at the bottom.

## Export
- Formats: **JPEG** (quality `50–100%`) or **PNG**.
- Sizes: **Full resolution**, `4096 px`, or `2048 px`.
- Color spaces: **sRGB** or **Display P3** (with embedded ICC v2.1 profile).
- Metadata: optional **EXIF / XMP / IPTC** preservation (orientation normalized, thumbnails stripped) and optional **Strip GPS location**.
- Saves to `Pictures/LightSpot` via `MediaStore` and auto-closes with a confirmation toast.

## Not yet built in the UI
The C++ engine already supports these operations, which do not yet have dedicated interactive canvas UI in `:app`:
- Point **Tone Curve** draggable graph (`curve`)
- Interactive **Crop & Straighten** drag handles
- **Local Masking** canvas (`local`: radial, linear, brush, luminance, color range)
- Tap-to-retouch **Healing** (`heal`) and **Red-Eye** (`red-eye`)
- `.cube` **LUT** importer (`lut`), **Overlay / Double Exposure** (`overlay`), and **Exposure Fusion** (`fuseExposures`)
