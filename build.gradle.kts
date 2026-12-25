// Top-level build file where you can add configuration options common to all
// sub-projects/modules.
buildscript {
    dependencies {
        // AGP has built-in Kotlin support, so modules don't apply a Kotlin
        // plugin. This only overrides the Kotlin version that AGP defaults to.
        classpath(libs.kotlin.gradle.plugin)
    }
}

plugins {
    alias(libs.plugins.android.application) apply false
}
