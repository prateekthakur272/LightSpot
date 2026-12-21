plugins {
    alias(libs.plugins.android.library)
}

// OpenCV is linked and reported by buildInfo, but no engine feature calls it yet. It costs about 30 MB per ABI in
// the APK, so it can be left out with `-Plightspot.opencv=false` (or in gradle.properties). Default: on.
val useOpenCv = providers.gradleProperty("lightspot.opencv").map { it.toBoolean() }.getOrElse(true)

android {
    namespace = "io.github.prateekthakur272.engine"
    compileSdk {
        version = release(37)
    }

    defaultConfig {
        minSdk = 24

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        externalNativeBuild {
            cmake {
                cppFlags("")
                // OpenCV's native library is shared and needs the shared C++ runtime.
                arguments(
                    "-DANDROID_STL=c++_shared",
                    "-DLIGHTSPOT_WITH_OPENCV=${if (useOpenCv) "ON" else "OFF"}",
                    "-DLIGHTSPOT_WITH_VULKAN=ON",
                )
            }
        }
    }

    externalNativeBuild {
        cmake {
            path("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
    packaging {
        // OpenCV's AAR bundles libc++_shared.so too; the app that consumes this module needs the same rule.
        jniLibs.pickFirsts += "**/libc++_shared.so"
    }
    buildFeatures {
        // Exposes the native part of the OpenCV AAR to CMake via find_package(OpenCV CONFIG).
        prefab = true
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }
}

dependencies {
    implementation(libs.androidx.appcompat)
    implementation(libs.androidx.core.ktx)
    implementation(libs.material)
    if (useOpenCv) implementation(libs.opencv)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.espresso.core)
    androidTestImplementation(libs.androidx.junit)
}