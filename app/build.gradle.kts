import org.jetbrains.kotlin.gradle.ExperimentalKotlinGradlePluginApi
import org.jetbrains.kotlin.powerassert.gradle.PowerAssertCompilationFilter

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.power.assert)
    id("io.github.maceip.native-checks")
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

        externalNativeBuild {
            cmake {
                // Lets native code call APIs newer than minSdk behind __builtin_available checks,
                // and makes it an error to call them without one.
                arguments += "-DANDROID_WEAK_API_DEFS=ON"
                if (providers.gradleProperty("forceSoftwareRenderer").orNull == "true") {
                    arguments += "-DAPP_SOFTWARE_RENDERER=ON"
                }
            }
        }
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

    testOptions {
        // Touches that arrive during a system animation, such as rotating the screen, get lost.
        animationsDisabled = true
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
        // since Kotlin 1.6 is on by default. LanguageFeaturesTest has examples.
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

        // Warn when the result of one of our own functions is dropped, not just stdlib ones. This
        // is a flag because AGP's built-in Kotlin ignores kotlin.returnValueCheckerMode.
        freeCompilerArgs.add("-Xreturn-value-checker=full")
    }
}

// Failed assertions print the value of every subexpression. These are kotlin.test functions because
// kotlin.assert is a no-op on Android devices, where JVM assertions are disabled.
@OptIn(ExperimentalKotlinGradlePluginApi::class)
powerAssert {
    functions = setOf("kotlin.test.assertTrue", "kotlin.test.assertEquals")
    // The default filter only matches a compilation named "test", which Android variants don't have
    // (KT-68534). These are debugUnitTest, debugAndroidTest and so on.
    compilationFilter = PowerAssertCompilationFilter { it.name.endsWith("Test") }
    // Only needed by functions annotated with @PowerAssert, and the plugin adds it without a
    // version, which doesn't resolve with AGP's built-in Kotlin.
    addRuntimeDependency = false
}

nativeChecks {
    vulkanValidation = true
    benchmarks {
        target = "app_benchmarks"
        cmakeArguments.add("-DAPP_BENCHMARKS=ON")
        // The frame benchmarks sleep between frames, so they would take minutes to compare.
        arguments.add("--benchmark_filter=-frame")
    }
}

// Only instrumented variants need the native test library and its Prefab dependencies.
// The native-checks plugin creates releaseCheck after the main DSL is evaluated.
androidComponents.onVariants { variant ->
    if (variant.buildType == "debug" || variant.buildType == "releaseCheck") {
        variant.externalNativeBuild!!.arguments.add("-DAPP_NATIVE_TESTS=ON")
        dependencies.add("${variant.name}Implementation", libs.androidx.test.ext.junit.gtest)
        dependencies.add("${variant.name}Implementation", libs.googletest)
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.appcompat)
    implementation(libs.material)
    implementation(libs.androidx.constraintlayout)
    testImplementation(libs.junit)
    testImplementation(libs.kotlin.test.junit)
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.androidx.test.espresso.core)
    androidTestImplementation(libs.kotlin.test.junit)
}
