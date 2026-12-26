package io.github.maceip.nativechecks

import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.provider.Property
import org.gradle.api.services.BuildService
import org.gradle.api.services.BuildServiceParameters
import org.gradle.api.services.ServiceReference
import org.gradle.api.tasks.CacheableTask
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.Internal
import org.gradle.api.tasks.OutputDirectory
import org.gradle.api.tasks.OutputFile
import org.gradle.api.tasks.TaskAction
import org.gradle.work.DisableCachingByDefault
import java.io.File
import java.net.URI
import java.security.MessageDigest
import java.util.zip.ZipInputStream

private const val LAYER = "VK_LAYER_KHRONOS_validation"

/** Gets the Khronos validation layer, laid out like a jniLibs directory. */
@CacheableTask
public abstract class DownloadVulkanLayerTask : DefaultTask() {
    @get:Input
    internal val version = "1.4.370.0"

    @get:OutputDirectory
    public abstract val outputDirectory: DirectoryProperty

    @TaskAction
    internal fun download() {
        val url = "https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/" +
            "vulkan-sdk-$version/android-binaries-$version.zip"
        val bytes = URI(url).toURL().openStream().use { it.readBytes() }
        val digest = MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }
        check(digest == SHA_256) { "$url has changed: its SHA-256 is $digest, not $SHA_256" }

        val output = outputDirectory.get().asFile
        output.deleteRecursively()
        ZipInputStream(bytes.inputStream()).use { zip ->
            for (entry in generateSequence { zip.nextEntry }) {
                val abi = ABIS.find { entry.name.endsWith("/$it/lib$LAYER_FILE.so") } ?: continue
                File(output, abi).apply { mkdirs() }.resolve("lib$LAYER_FILE.so").writeBytes(zip.readBytes())
            }
        }
        check(output.list()?.size == ABIS.size) { "$url doesn't have the layer for ${ABIS.joinToString()}" }
    }

    private companion object {
        const val LAYER_FILE = "VkLayer_khronos_validation"
        const val SHA_256 = "fc64f2a2276d78fbc77b9b35fe186d6ac835ff2585a89305d9b2d2c5eff63bf2"

        // Google Play only takes apps that have 64-bit code, so that's what devices run.
        val ABIS = listOf("arm64-v8a", "x86_64")
    }
}

/**
 * Has Android load the validation layer into one app, and collects what it logs. The settings for
 * that are global and survive a reboot, so [close] restores them even if the build fails.
 */
internal abstract class VulkanValidationService : BuildService<BuildServiceParameters.None>, AutoCloseable {
    private class Session(val adb: Adb, val oldSettings: Map<String, String>, val logcat: Process)

    private var session: Session? = null

    @Synchronized
    fun start(adb: Adb, app: String, layerPackage: String, log: File) {
        close()
        val sdk = adb.shell("getprop ro.build.version.sdk").trim().toInt()
        if (sdk < 30) throw GradleException("Vulkan validation needs Android 11 or newer, and ${adb.serial} has API $sdk.")
        val newSettings = mapOf(
            "enable_gpu_debug_layers" to "1",
            "gpu_debug_app" to app,
            "gpu_debug_layers" to LAYER,
            "gpu_debug_layer_app" to layerPackage,
        )
        val oldSettings = newSettings.mapValues { (name) -> adb.shell("settings get global $name").trim() }
        log.parentFile.mkdirs()
        // Reads the log as it's written, because it's too small to hold a whole test run.
        val logcat = adb.start("logcat", "-T", "1", "-v", "tag", "VALIDATION:V", "vulkan:V", "*:S", output = log)
        session = Session(adb, oldSettings, logcat)
        for ((name, value) in newSettings) adb.shell("settings put global $name $value")
    }

    @Synchronized
    override fun close() {
        val (adb, oldSettings, logcat) = session?.let { Triple(it.adb, it.oldSettings, it.logcat) } ?: return
        session = null
        logcat.destroy()
        logcat.waitFor()
        for ((name, value) in oldSettings) {
            adb.shell(if (value == "null") "settings delete global $name" else "settings put global $name '$value'")
        }
    }
}

/** Fails if the app made mistakes with Vulkan while its device tests ran. */
@DisableCachingByDefault(because = "It depends on what happened on the device")
public abstract class CheckVulkanLogTask : DefaultTask() {
    @get:ServiceReference
    internal abstract val service: Property<VulkanValidationService>

    @get:Internal
    public abstract val log: RegularFileProperty

    @get:OutputFile
    public abstract val report: RegularFileProperty

    @TaskAction
    internal fun check() {
        service.get().close()
        val log = log.get().asFile.takeIf { it.exists() }?.readText().orEmpty()
        val mistakes = findVulkanMistakes(log)
        report.get().asFile.writeText(
            when {
                mistakes == null -> "The app didn't use Vulkan during its device tests, so there was nothing to check.\n"
                mistakes.isEmpty() -> "The app used Vulkan during its device tests without mistakes.\n"
                else -> mistakes.joinToString("\n\n", postfix = "\n")
            },
        )
        when {
            mistakes == null -> logger.warn(report.get().asFile.readText().trim())
            mistakes.isNotEmpty() -> throw GradleException(
                "The app used Vulkan incorrectly during its device tests:\n\n${mistakes.joinToString("\n\n")}",
            )
        }
    }
}

/** Returns each different mistake once, or null if the validation layer was never loaded. */
internal fun findVulkanMistakes(log: String): List<String>? {
    if ("Loaded layer $LAYER" !in log) return null
    // Messages have several lines, and logcat repeats the tag on each of them.
    return log.lines().filter { it.contains("VALIDATION") }
        .map { it.substringAfter("VALIDATION").substringAfter(":").trim() }
        .joinToString("\n")
        .split(Regex("(?=Validation (?:Error|Warning|Performance Warning): \\[)"))
        .filter { it.startsWith("Validation ") }
        .distinctBy { it.substringAfter('[').substringBefore(']').trim() }
        .map { it.trim() }
}
