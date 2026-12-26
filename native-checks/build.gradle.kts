plugins {
    `java-gradle-plugin`
    `maven-publish`
    alias(libs.plugins.kotlin.jvm)
}

group = "io.github.maceip"
version = "0.1.0"

kotlin {
    explicitApi()
    compilerOptions {
        // The oldest Java that the Android Gradle plugin runs on.
        jvmTarget = org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17
    }
}

java {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
}

dependencies {
    // Projects bring their own version of the Android Gradle plugin.
    compileOnly(libs.android.gradle.api)
    testImplementation(libs.kotlin.test.junit)
}

gradlePlugin {
    plugins.create("nativeChecks") {
        id = "io.github.maceip.native-checks"
        implementationClass = "io.github.maceip.nativechecks.NativeChecksPlugin"
        displayName = "Checks for Android apps with native code"
        description = "Finds native libraries that don't support 16 KB pages, native code that got slower, " +
            "and problems that only show up in release builds."
    }
}
