# Getting started

## Requirements
- **Android Studio** (latest stable)
- **JDK 11+** (project targets Java 11 bytecode)
- **Android SDK 37** (`compileSdk = 37`, `targetSdk = 37`, `minSdk = 24`)
- **Android NDK 27+** and **CMake 3.22.1** (for `:engine` native C++20 compilation)

No API keys, Firebase configs, or accounts are required — LightSpot is completely offline.

## Build & install

```sh
# Compile Kotlin & verify resources
./gradlew :app:compileDebugKotlin :app:processDebugResources

# Build debug APK
./gradlew :app:assembleDebug

# Install onto a connected device or emulator
./gradlew :app:installDebug
```

## Optional OpenCV flag
OpenCV 4.13 is linked into `:engine` by default (`lightspot.opencv=true`). Leave it out to shrink the native libraries significantly:

```sh
./gradlew :app:assembleDebug -Plightspot.opencv=false
```

## Running engine tests

### Host C++20 unit tests
Build and run the dependency-free native test suite directly on macOS/Linux:

```sh
cmake -S engine/src/main/cpp -B /tmp/lightspot-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/lightspot-build -j
/tmp/lightspot-build/tests/lightspot_tests
```

### Android instrumented tests
```sh
./gradlew :engine:connectedDebugAndroidTest
```

(If your device blocks Gradle's install flag, install the generated test APK with `adb install` and run:
`adb shell am instrument -w io.github.prateekthakur272.engine.test/androidx.test.runner.AndroidJUnitRunner`.)
