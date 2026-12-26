package io.github.maceip.nativechecks

import com.android.build.api.variant.BuiltArtifactsLoader
import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.file.ConfigurableFileCollection
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.provider.ListProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.CacheableTask
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.InputDirectory
import org.gradle.api.tasks.Internal
import org.gradle.api.tasks.OutputFile
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction
import java.io.File

/** Fails if the APK has native libraries that don't work on devices with 16 KB pages. */
@CacheableTask
public abstract class CheckPageSizesTask : DefaultTask() {
    @get:InputDirectory
    @get:PathSensitive(PathSensitivity.RELATIVE)
    public abstract val apkDirectory: DirectoryProperty

    @get:Internal
    internal abstract val apkLoader: Property<BuiltArtifactsLoader>

    /** Where dependencies keep their libraries, with the name of each dependency in [libraryOwners]. */
    @get:Internal
    internal abstract val libraryDirectories: ConfigurableFileCollection

    /** Pairs of a dependency and the path of its libraries, separated by a tab. */
    @get:Input
    internal abstract val libraryOwners: ListProperty<String>

    @get:OutputFile
    public abstract val report: RegularFileProperty

    @TaskAction
    internal fun check() {
        val apks = checkNotNull(apkLoader.get().load(apkDirectory.get())) { "There is no APK in ${apkDirectory.get()}" }
            .elements.map { File(it.outputFile) }
        val problems = apks.flatMap(::problemsIn).distinct()
        val checked = apks.sumOf { apk -> ApkFile(apk).use { it.entries.count(::isLibraryFor16KbPages) } }

        val text = when {
            problems.isNotEmpty() -> problems.joinToString("\n", postfix = "\n")
            checked == 0 -> "There are no 64-bit native libraries.\n"
            else -> "All $checked 64-bit native libraries support 16 KB pages.\n"
        }
        report.get().asFile.writeText(text)
        if (problems.isEmpty()) {
            logger.info(text.trim())
            return
        }
        throw GradleException(
            "These don't work on devices with 16 KB pages. From February 1, 2027, Google Play rejects updates " +
                "that have them, if the app targets Android 15 or newer:\n\n$text\n" +
                "Update the dependency, or for your own code use NDK r28 or newer. " +
                "https://developer.android.com/guide/practices/page-sizes",
        )
    }

    private fun problemsIn(apk: File): List<String> = ApkFile(apk).use { zip ->
        zip.entries.filter(::isLibraryFor16KbPages).mapNotNull { entry ->
            val problem = ElfFile.parse(zip.read(entry))?.problemWith16KbPages()
                ?: "isn't aligned to 16 KB in the APK".takeIf { !entry.isCompressed && entry.dataOffset % PAGE_16_KB != 0L }
                ?: return@mapNotNull null
            "  ${entry.name.removePrefix("lib/")} $problem${ownerOf(entry)}"
        }
    }

    private fun isLibraryFor16KbPages(entry: ApkFile.Entry) =
        entry.name.endsWith(".so") && (entry.name.startsWith("lib/arm64-v8a/") || entry.name.startsWith("lib/x86_64/"))

    /** Names the dependency that a library comes from, if it isn't this project's own. */
    private fun ownerOf(entry: ApkFile.Entry): String {
        val owners = libraryOwners.get().map { it.split('\t') }
            .filter { (_, directory) -> File(directory, entry.name.removePrefix("lib/")).exists() }
            .map { (owner) -> owner }
        return if (owners.isEmpty()) "" else ", from ${owners.joinToString(" or ")}"
    }
}
