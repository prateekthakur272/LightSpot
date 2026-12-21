plugins {
    alias(libs.plugins.android.library)
}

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
                    "-DLIGHTSPOT_WITH_OPENCV=ON",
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
    implementation(libs.opencv)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.espresso.core)
    androidTestImplementation(libs.androidx.junit)
}