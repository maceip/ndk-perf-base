plugins {
    alias(libs.plugins.android.library)
}

android {
    namespace = "io.github.maceip.guestruntime"
    compileSdk {
        version = release(37) { minorApiLevel = 2 }
    }
    ndkVersion = "31.0.16996043"

    defaultConfig {
        // The first version that keeps a process's exit status, which GuestProcess needs.
        minSdk = 30
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk {
            // Linux programs for Android are built for these, and 32-bit ones can't run on new phones.
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        aarMetadata {
            // Apps don't need the version that this is built with, which is the default.
            minCompileSdk = 30
        }
        externalNativeBuild {
            cmake {
                arguments += "-DANDROID_WEAK_API_DEFS=ON"
                // This is all C, so apps can use it with any C++ library or none.
                arguments += "-DANDROID_STL=none"
            }
        }
    }

    buildTypes {
        debug {
            externalNativeBuild {
                cmake {
                    arguments += "-DGUEST_RUNTIME_TESTS=ON"
                }
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "4.4.5"
        }
    }

    testOptions {
        animationsDisabled = true
        // Pages of 16 KB only matter to apps for newer versions.
        targetSdk {
            version = release(37)
        }
    }

    packaging {
        // The tests start programs, which have to be files for that.
        jniLibs.useLegacyPackaging = true
    }

    buildFeatures {
        prefabPublishing = true
    }
    prefab {
        create("guest_runtime") {
            headers = "src/main/cpp/include"
        }
    }
}

kotlin {
    explicitApi()
}

dependencies {
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.androidx.test.espresso.core)
    androidTestImplementation(libs.kotlin.test.junit)
}
