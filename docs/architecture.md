# Architecture

LightSpot consists of two Gradle modules:

```
:app     Kotlin + Jetpack Compose UI, adaptive Phone / Tablet / Desktop layouts,
         local file-backed project store, MediaStore export.
:engine  Platform-independent C++20 photo-editing engine (linear-light RGBA32F),
         JNI bridge (engine.cpp), Kotlin wrapper (LightSpot.kt), vendored codecs.
```

## App module (`:app`)

Under `io.github.prateekthakur272.lightspot`:

```
data/
  ProjectStore.kt           File-backed non-destructive project store (filesDir/projects/<id>/)
engine/
  EditorController.kt       Owns LightSpotEngine, LightSpotImage, EditHistory, real-time render loop
  EditDocumentHelper.kt     Pure Kotlin JSON mutations (schemaVersion: 1, operations[])
  ImageSourceLoader.kt      Native decode + LibRaw open + Android ImageDecoder fallback
  ToolCatalogMapper.kt      Groups engine OperationInfo into UI categories
ui/
  theme/                    Calibrated neutral darkroom palette (#0C0C0D / #141416 / #E8AD45)
  components/               AppIcons (unique 1-to-1 vector per tool), HistogramOverlay,
                            EditStackSheet / Dialog, ExportSheet / Dialog
  screens/
    HomeScreen.kt           Recent edits gallery + Photo Picker + RAW file picker
    EditorScreen.kt         Responsive breakpoint switch + Snapseed-style mobile editor
    StudioEditorLayout.kt   Tablet & Desktop studio workstation (Canvas | Adjustments | Tools Rail)
```

## Data & render flow

```
User drags slider (onValueChange)
       │
       ├──▶ Local Compose state updates thumb immediately (60/120 fps)
       │
       └──▶ EditorController.updateParam(..., interactive = true)
                  │
                  ├── EditHistory.commit(nextJson, coalesceKey)
                  ├── pendingRender.set(RenderRequest(nextJson, interactive))
                  │
                  └── Single worker thread loop (latest-wins, no queue backlog):
                        ├── interactive = true  ──▶ maxDim = 640px, GpuMode.AUTO
                        ├── interactive = false ──▶ maxDim = 1280px + histogram update
                        └── Each finished frame immediately updates previewBitmap
```

- **Why in-flight drag frames aren't cancelled**: cancelling on every ~16 ms drag tick prevents any render from finishing until finger release. Instead, `pendingRender` overwrites any queued request so there is never a backlog, while letting the active fast frame finish and paint onto screen live.
- **Debounced persistence**: `project.json` and thumbnail JPEG writes are debounced by 450 ms during drags and flushed immediately on `closeSession()` so the Home gallery always reflects the latest edit.

## Native engine (`:engine`)

See [engine/src/main/cpp/README.md](../engine/src/main/cpp/README.md) for deep technical details:

- **Working format**: linear-light RGBA32F (sRGB primaries) between decode and display.
- **Graph & caching**: `Renderer` hashes `(source uid, proxy size, upstream key, type, version, canonical params)` into an LRU `RenderCache` (default 256 MiB, trimmed via `onTrimMemory`).
- **Low-pass planes**: large-radius filters (clarity, ambiance, tonal contrast, glow, drama, lens blur, HDR, dehaze, halation) sample from reduced-size planes for exact tiled exports without huge margins.
- **Tiled full-resolution export**: streams horizontal bands to an atomic `<path>.part` file sink before renaming into place and publishing via Android `MediaStore`.
- **Vulkan compute**: `gpu/shaders/pointwise.comp` accelerates consecutive per-pixel operations (`GpuMode.AUTO`); exports always run on the CPU reference path.

## Adaptive UI breakpoints

`EditorScreen.kt` inspects `BoxWithConstraints`:

| Window width | Layout | Modals |
|---|---|---|
| `< 600 dp` | Mobile Snapseed-style fixed-preview editor (`LOOKS` / `TOOLS` / `EXPORT`) | `ModalBottomSheet` |
| `600–1023 dp` | Tablet studio (`Canvas | Adjustments 336 dp | Tools rail 96 dp`) | Centered `Dialog` |
| `>= 1024 dp` | Googlebook studio (`Canvas + status strip | Adjustments 392 dp | Tools rail 112 dp`) | Centered `Dialog` |
