package io.github.maceip.nativechecks

import com.android.build.api.artifact.SingleArtifact
import com.android.build.api.dsl.ApplicationExtension
import com.android.build.api.variant.ApplicationAndroidComponentsExtension
import com.android.build.api.variant.ApplicationVariant
import com.android.build.api.variant.DeviceTestBuilder
import com.android.build.api.variant.HostTestBuilder
import org.gradle.api.Plugin
import org.gradle.api.Project
import org.gradle.api.attributes.Attribute
import org.gradle.api.services.BuildService
import org.gradle.api.services.BuildServiceParameters
import org.gradle.api.tasks.Copy
import org.gradle.api.tasks.TaskProvider
import java.io.File

internal const val PLUGIN_ID = "io.github.maceip.native-checks"

/** Release code, but signed with the debug key so that it can be installed. */
private const val RELEASE_CHECK = "releaseCheck"
private const val BENCHMARK = "nativeBenchmark"
private const val GROUP = "verification"

/** Makes tasks that use the phone wait for each other. */
internal abstract class DeviceLock : BuildService<BuildServiceParameters.None>

/** Adds `checkNative`, which checks that an app with native code is ready for release. */
public class NativeChecksPlugin : Plugin<Project> {
    override fun apply(project: Project) {
        val extension = project.extensions.create("nativeChecks", NativeChecksExtension::class.java)
        extension.vulkanValidation.convention(false)
        extension.benchmarks.abi.convention("arm64-v8a")
        extension.benchmarks.baseline.convention("main")
        extension.benchmarks.maxSlowdownPercent.convention(5)
        extension.benchmarks.singleCore.convention(true)
        project.plugins.withId("com.android.application") { configure(project, extension) }
    }

    private fun configure(project: Project, extension: NativeChecksExtension) {
        val android = project.extensions.getByType(ApplicationAndroidComponentsExtension::class.java)
        val deviceLock = project.gradle.sharedServices.registerIfAbsent("$PLUGIN_ID.device", DeviceLock::class.java) {
            it.maxParallelUsages.set(1)
        }
        val checkPageSizes = project.tasks.register("checkPageSizes") {
            it.group = GROUP
            it.description = "Checks that the release build's native libraries work on devices with 16 KB pages."
        }
        val checkRelease = project.tasks.register("checkReleaseOnDevice") {
            it.group = GROUP
            it.description = "Runs the device tests on the release build."
        }
        val checkNative = project.tasks.register("checkNative") {
            it.group = GROUP
            it.description = "Checks that the app's native code is ready for release. Needs a connected phone."
            it.dependsOn(checkPageSizes, checkRelease)
        }

        android.finalizeDsl { addBuildTypes(project, it, extension) }
        android.beforeVariants { variant ->
            if (variant.buildType != RELEASE_CHECK && variant.buildType != BENCHMARK) return@beforeVariants
            variant.hostTests[HostTestBuilder.UNIT_TEST_TYPE]?.enable = false
            variant.deviceTests[DeviceTestBuilder.ANDROID_TEST_TYPE]?.enable = variant.buildType == RELEASE_CHECK
        }
        android.onVariants { variant ->
            val name = variant.name.replaceFirstChar(Char::uppercase)
            when (variant.buildType) {
                BENCHMARK -> {
                    val compare = addBenchmarks(project, android, extension.benchmarks, variant, name)
                    compare.configure {
                        it.usesService(deviceLock)
                        it.mustRunAfter(checkRelease)
                    }
                    checkNative.configure { it.dependsOn(compare) }
                }
                RELEASE_CHECK -> {
                    val test = "connected${name}AndroidTest"
                    project.tasks.configureEach { if (it.name == test) it.usesService(deviceLock) }
                    checkRelease.configure { it.dependsOn(test) }
                    if (extension.vulkanValidation.get()) {
                        val checkLog = addVulkanValidation(project, android, variant, name, test)
                        checkRelease.configure { it.dependsOn(checkLog) }
                    }
                }
                else -> {
                    val check = addPageSizeCheck(project, variant, name)
                    if (variant.buildType == "release") checkPageSizes.configure { it.dependsOn(check) }
                }
            }
        }
    }

    private fun addBuildTypes(project: Project, android: ApplicationExtension, extension: NativeChecksExtension) {
        val release = android.buildTypes.getByName("release")
        android.buildTypes.create(RELEASE_CHECK) {
            it.initWith(release)
            it.matchingFallbacks += "release"
            it.signingConfig = android.signingConfigs.getByName("debug")
        }
        // Whatever only the release build has, this one needs too.
        android.sourceSets.getByName(RELEASE_CHECK).setRoot("src/release")
        for (kind in listOf("Api", "Implementation", "CompileOnly", "RuntimeOnly")) {
            val source = project.configurations.findByName("release$kind") ?: continue
            project.configurations.findByName("$RELEASE_CHECK$kind")?.extendsFrom(source)
        }

        val benchmarks = extension.benchmarks
        if (!benchmarks.target.isPresent) return
        android.buildTypes.create(BENCHMARK) {
            it.initWith(release)
            it.matchingFallbacks += "release"
        }
    }

    private fun addPageSizeCheck(project: Project, variant: ApplicationVariant, name: String): TaskProvider<CheckPageSizesTask> {
        val libraries = variant.runtimeConfiguration.incoming.artifactView { view ->
            view.attributes.attribute(Attribute.of("artifactType", String::class.java), "android-jni")
        }.artifacts
        return project.tasks.register("check${name}PageSizes", CheckPageSizesTask::class.java) { task ->
            task.group = GROUP
            task.description = "Checks that the ${variant.name} build's native libraries work on devices with 16 KB pages."
            task.apkDirectory.set(variant.artifacts.get(SingleArtifact.APK))
            task.apkLoader.set(variant.artifacts.getBuiltArtifactsLoader())
            task.libraryDirectories.from(libraries.artifactFiles)
            task.libraryOwners.set(
                libraries.resolvedArtifacts.map { all ->
                    all.map { "${it.id.componentIdentifier.displayName}\t${it.file.path}" }
                },
            )
            task.report.set(project.layout.buildDirectory.file("reports/native-checks/${variant.name}-page-sizes.txt"))
        }
    }

    private fun addVulkanValidation(
        project: Project,
        android: ApplicationAndroidComponentsExtension,
        variant: ApplicationVariant,
        name: String,
        test: String,
    ): TaskProvider<CheckVulkanLogTask> {
        val deviceTest = checkNotNull(variant.deviceTests[DeviceTestBuilder.ANDROID_TEST_TYPE]) {
            "${variant.name} has no device tests"
        }
        val download = project.tasks.register("download${name}VulkanLayer", DownloadVulkanLayerTask::class.java)
        // The layer goes in the test APK, so that the app itself is what users get.
        deviceTest.sources.jniLibs?.addGeneratedSourceDirectory(download, DownloadVulkanLayerTask::outputDirectory)
        val manifest = project.tasks.register("generate${name}VulkanManifest", GenerateManifestTask::class.java)
        variant.sources.manifests.addGeneratedManifestFile(manifest, GenerateManifestTask::manifest)

        val service = project.gradle.sharedServices
            .registerIfAbsent("$PLUGIN_ID.vulkan", VulkanValidationService::class.java) {}
        val log = project.layout.buildDirectory.file("native-checks/${variant.name}-vulkan.log")
        val adb = android.sdkComponents.adb
        val serial = project.providers.environmentVariable("ANDROID_SERIAL")
        val app = variant.applicationId
        val layerPackage = deviceTest.applicationId
        val checkLog = project.tasks.register("check${name}VulkanLog", CheckVulkanLogTask::class.java) {
            it.service.set(service)
            it.usesService(service)
            it.log.set(log)
            it.report.set(project.layout.buildDirectory.file("reports/native-checks/${variant.name}-vulkan.txt"))
            it.mustRunAfter(test)
        }
        project.tasks.configureEach { task ->
            if (task.name != test) return@configureEach
            task.usesService(service)
            task.finalizedBy(checkLog)
            task.doFirst {
                val device = Adb.connect(adb.get().asFile, serial.orNull)
                service.get().start(device, app.get(), layerPackage.get(), log.get().asFile)
            }
        }
        return checkLog
    }

    private fun addBenchmarks(
        project: Project,
        android: ApplicationAndroidComponentsExtension,
        options: BenchmarkOptions,
        variant: ApplicationVariant,
        name: String,
    ): TaskProvider<CompareBenchmarksTask> {
        val target = options.target.get()
        val binaries = project.layout.buildDirectory.dir("native-checks/$target").get().asFile
        checkNotNull(variant.externalNativeBuild) { "${project.path} doesn't build native code, so it can't have benchmarks" }.apply {
            abiFilters.set(setOf(options.abi.get()))
            targets.set(setOf(target))
            arguments.addAll(options.cmakeArguments)
            arguments.add("-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=$binaries")
        }
        val build = project.tasks.register("build${name}s") {
            it.group = GROUP
            it.description = "Builds the native benchmarks."
            it.dependsOn("externalNativeBuild$name")
        }
        val root = project.rootDir
        return project.tasks.register("compare${name}s", CompareBenchmarksTask::class.java) { task ->
            task.group = GROUP
            task.description = "Checks on a connected phone that native code didn't get slower on this branch."
            task.dependsOn(build)
            task.executable.set(File(binaries, target))
            task.buildTask.set("${project.path.trimEnd(':')}:${build.name}")
            task.baseline.set(project.providers.gradleProperty("nativeChecks.baseline").orElse(options.baseline))
            task.arguments.set(options.arguments)
            task.maxSlowdownPercent.set(options.maxSlowdownPercent)
            task.singleCore.set(options.singleCore)
            task.rootDirectory.set(root)
            task.baselineDirectory.set(project.layout.buildDirectory.dir("native-checks/baselines"))
            task.sdkDirectory.set(android.sdkComponents.sdkDirectory)
            task.adb.set(android.sdkComponents.adb)
            task.serial.set(project.providers.environmentVariable("ANDROID_SERIAL"))
            task.report.set(project.layout.buildDirectory.file("reports/native-checks/${variant.name}.txt"))
            task.outputs.upToDateWhen { false }
        }
    }
}
