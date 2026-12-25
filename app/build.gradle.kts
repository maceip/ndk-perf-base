plugins {
    alias(libs.plugins.android.application)
}

android {
    namespace = "com.example.myapplication"
    compileSdk {
        // The newest finalized APIs. `preview("38.0-beta2")` also works, but AGP
        // then marks every APK (even release) as testOnly, so it can't be
        // published and needs `adb install -t`.
        version = release(37) { minorApiLevel = 2 }
    }
    buildToolsVersion = "38.0.0-rc2"
    ndkVersion = "31.0.16996043"

    defaultConfig {
        applicationId = "com.example.myapplication"
        // The oldest API level supported by AndroidX. The NDK supports 23+.
        minSdk = 24
        targetSdk = 37
        versionCode = 1
        versionName = "1.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }

    compileOptions {
        // Also used as the Kotlin JVM target.
        sourceCompatibility = JavaVersion.VERSION_25
        targetCompatibility = JavaVersion.VERSION_25
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "4.4.5"
        }
    }

    buildFeatures {
        prefab = true
        viewBinding = true
    }
}

dependencies {
    implementation(libs.androidx.appcompat)
    implementation(libs.androidx.constraintlayout)
    implementation(libs.androidx.core)
    implementation(libs.androidx.test.ext.junit.gtest)
    implementation(libs.googletest)
    implementation(libs.material)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.test.espresso.core)
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.androidx.test.runner)
}
