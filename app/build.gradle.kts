import org.jetbrains.kotlin.gradle.ExperimentalKotlinGradlePluginApi
import org.jetbrains.kotlin.gradle.dsl.ReturnValueCheckerMode

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.power.assert)
}

android {
    namespace = "com.example.myapplication"
    compileSdk {
        version = release(37) { minorApiLevel = 2 }
    }
    ndkVersion = "31.0.16996043"

    defaultConfig {
        applicationId = "com.example.myapplication"
        minSdk = 24
        targetSdk = 37
        versionCode = 1
        versionName = "1.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }

    // Kotlin's jvmTarget follows targetCompatibility.
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_21
        targetCompatibility = JavaVersion.VERSION_21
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

kotlin {
    compilerOptions {
        // Opt in to the bug fixes that become the default in the next language version.
        progressiveMode = true

        // Language features that still need a flag in this compiler. Everything else that is new
        // since Kotlin 1.6 is on by default. LanguageFeaturesTest covers each entry.
        freeCompilerArgs.addAll(
            "-Xcallable-references-to-contextual",
            "-Xcollection-literals",
            "-Xcompanion-blocks-and-extensions",
            "-Xcontext-sensitive-resolution",
            "-Xeager-lambda-analysis",
            "-Xexplicit-context-arguments",
            "-Xfull-value-classes",
            "-Xlocal-type-aliases",
            "-Xname-based-destructuring=complete",
            "-Xrich-errors",
            "-Xstrict-equality-for-structural-classes",
        )
    }

    // Warn whenever the result of one of our own functions is dropped, not just stdlib ones.
    @OptIn(ExperimentalKotlinGradlePluginApi::class)
    returnValueCheckerMode = ReturnValueCheckerMode.Full
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.appcompat)
    implementation(libs.material)
    implementation(libs.androidx.constraintlayout)
    implementation(libs.androidx.test.ext.junit.gtest)
    implementation(libs.googletest)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.androidx.test.espresso.core)
}
