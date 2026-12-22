# Contributing

## Conventions
- Keep all editing math inside `:engine` (platform-independent C++20, no Android/Compose dependencies).
- Keep `:app` focused on presentation, non-destructive project storage, and platform pickers/export.
- **Edit document schema**: root JSON must always include `"schemaVersion": 1` and `"operations": [...]`.
- **Icons**: every operation added to the engine should get a distinct vector icon in `app/src/main/java/io/github/prateekthakur272/lightspot/ui/components/AppIcons.kt` and a branch in `AppIcons.forTool(type)`.
- **Theme**: use the calibrated darkroom tokens from `ui/theme/Color.kt` (`#0C0C0D`, `#141416`, `#1C1C1F`, `#26262A`, `#E8AD45`).
- **Adaptive layouts**: test changes across both narrow (`< 600 dp`, mobile Snapseed-style) and wide (`>= 600 dp`, tablet/desktop studio) widths. Use centered `Dialog`s on wide screens and `ModalBottomSheet`s on phones.

## Adding a new engine operation
1. Implement and register the operation in `engine/src/main/cpp/graph/` with accurate parameter metadata (`min`, `max`, `step`, `default`, `choices`).
2. Add or update golden regression tests (`engine/src/main/cpp/tests/test_golden.cpp`).
3. Map the operation's `type` to a category in `ToolCatalogMapper.kt` and an icon in `AppIcons.forTool()`.
4. Run both host C++ tests and `:app:compileDebugKotlin`.

## Checks to run before committing

```sh
./gradlew :app:compileDebugKotlin :app:processDebugResources --no-daemon
```
