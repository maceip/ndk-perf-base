package io.github.maceip.nativechecks

import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.file.ArchiveOperations
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.file.FileSystemOperations
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.provider.ListProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.InputFile
import org.gradle.api.tasks.Internal
import org.gradle.api.tasks.Optional
import org.gradle.api.tasks.OutputFile
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction
import org.gradle.work.DisableCachingByDefault
import java.io.File
import javax.inject.Inject

/** Fails if benchmarks got slower than they were where this branch started. */
@DisableCachingByDefault(because = "It measures a device")
public abstract class CompareBenchmarksTask : DefaultTask() {
    @get:InputFile
    @get:PathSensitive(PathSensitivity.NONE)
    public abstract val executable: RegularFileProperty

    @get:Input
    public abstract val baseline: Property<String>

    @get:Input
    public abstract val arguments: ListProperty<String>

    @get:Input
    public abstract val maxSlowdownPercent: Property<Int>

    @get:Input
    public abstract val singleCore: Property<Boolean>

    /** The task that builds [executable], with its project. The baseline is built with it too. */
    @get:Input
    internal abstract val buildTask: Property<String>

    @get:Internal
    internal abstract val rootDirectory: DirectoryProperty

    @get:Internal
    internal abstract val baselineDirectory: DirectoryProperty

    @get:Internal
    internal abstract val sdkDirectory: DirectoryProperty

    @get:Internal
    internal abstract val adb: RegularFileProperty

    @get:Input
    @get:Optional
    internal abstract val serial: Property<String>

    @get:OutputFile
    public abstract val report: RegularFileProperty

    @get:Inject
    internal abstract val archives: ArchiveOperations

    @get:Inject
    internal abstract val files: FileSystemOperations

    @TaskAction
    internal fun compare() {
        val commit = git("merge-base", "HEAD", baseline.get())
        val description = git("log", "-1", "--format=%h (%s)", commit)
        val before = buildBaseline(commit)
        if (before == null) {
            finish("$description doesn't use this plugin yet, so there are no benchmarks to compare with.\n")
            return
        }

        val adb = Adb.connect(adb.get().asFile, serial.orNull)
        if (adb.isEmulator) throw GradleException("Benchmarks need a real phone. Emulators don't show how fast code is on one.")
        val limit = maxSlowdownPercent.get()
        val directory = "/data/local/tmp/native-checks"
        try {
            adb.shell("rm -rf $directory && mkdir $directory")
            adb.push(before, "$directory/before")
            adb.push(executable.get().asFile, "$directory/after")
            adb.shell("chmod +x $directory/before $directory/after")
            val run = Runner(adb, directory)
            val first = run.compare(filter = null)
            if (first.isEmpty()) throw GradleException("None of the benchmarks ran on both versions.")
            // Out of many benchmarks, a few look different by chance. They won't again.
            val changed = first.filter { it.isChange(limit) }.map { it.name }
            val confirmed = if (changed.isEmpty()) emptyMap() else {
                run.compare(filter = changed).filter { it.isChange(limit) }.associateBy { it.name }
            }
            val results = first.map { confirmed[it.name] ?: it }
            val slower = confirmed.values.filter { it.changePercent > 0 }

            finish("Compared with $description on ${adb.shell("getprop ro.product.model").trim()}:\n\n" + table(results, confirmed.keys))
            if (slower.isNotEmpty()) {
                throw GradleException(
                    "${slower.size} of ${first.size} benchmarks got more than $limit% slower: " +
                        slower.joinToString { "${it.name} by ${"%.0f".format(it.changePercent)}%" },
                )
            }
        } finally {
            adb.shell("rm -rf $directory")
        }
    }

    private fun finish(text: String) {
        report.get().asFile.writeText(text)
        logger.lifecycle(text.trimEnd())
    }

    private fun table(results: List<Comparison>, confirmed: Set<String>): String {
        val rows = results.map {
            val change = if (it.name in confirmed) "${"%+.0f".format(it.changePercent)}%" else "same"
            listOf(it.name, formatTime(it.before), formatTime(it.after), change)
        }
        val widths = List(4) { column -> rows.maxOf { it[column].length } }
        return rows.joinToString("") { row ->
            row[0].padEnd(widths[0]) + (1..3).joinToString("") { "  " + row[it].padStart(widths[it]) } + "\n"
        }
    }

    private inner class Runner(private val adb: Adb, private val directory: String) {
        private val prefix = if (singleCore.get()) "taskset ${fastestCore()} " else ""

        fun compare(filter: List<String>?): List<Comparison> {
            val before = mutableMapOf<String, MutableList<Double>>()
            val after = mutableMapOf<String, MutableList<Double>>()
            // Takes turns, and swaps who goes first, so that a phone that gets warmer or changes its
            // clocks affects both versions equally.
            repeat(ROUNDS) { round ->
                val order = listOf("before" to before, "after" to after)
                for ((name, times) in if (round % 2 == 0) order else order.reversed()) {
                    for ((benchmark, time) in run(name, filter)) times.getOrPut(benchmark, ::mutableListOf) += time
                }
            }
            return before.keys.filter { it in after }.map { Comparison(it, before.getValue(it), after.getValue(it)) }
        }

        private fun run(name: String, filter: List<String>?): Map<String, Double> {
            val all = listOf("--benchmark_min_time=0.05s") + arguments.get() +
                listOf("--benchmark_out=$directory/out.json", "--benchmark_out_format=json") +
                filter?.let { listOf("--benchmark_filter=^(${it.joinToString("|", transform = ::escapeRegex)})$") }.orEmpty()
            val output = adb.shell("cd $directory && rm -f out.json; $prefix./$name ${all.joinToString(" ", transform = ::quote)}")
            val json = adb.shell("cat $directory/out.json 2>/dev/null; true")
            if (json.isBlank()) throw GradleException("The benchmarks didn't finish:\n$output")
            return parseBenchmarks(json)
        }

        /** As a mask for taskset. */
        private fun fastestCore(): String {
            val cores = adb.shell("grep . /sys/devices/system/cpu/cpu[0-9]*/cpufreq/cpuinfo_max_freq").lines()
                .mapNotNull { Regex("/cpu(\\d+)/cpufreq/\\w+:(\\d+)").find(it)?.destructured }
                .map { (core, frequency) -> core.toInt() to frequency.toLong() }
            val fastest = cores.maxByOrNull { it.second } ?: throw GradleException("Can't tell which core is the fastest.")
            return (1L shl fastest.first).toString(16)
        }
    }

    /** Builds the benchmarks of [commit] in a copy of its files, unless that was done before. */
    private fun buildBaseline(commit: String): File? {
        val directory = baselineDirectory.get().asFile.resolve(commit)
        val built = directory.resolve("benchmarks")
        if (built.exists()) return built
        if (exec(rootDirectory.get().asFile, "git", "grep", "-q", "-F", PLUGIN_ID, commit, "--", ":/").first != 0) return null

        // A separate copy leaves the user's files and Git worktrees alone.
        val source = directory.resolve("source")
        val archive = directory.resolve("source.zip").apply { parentFile.mkdirs() }
        val root = rootDirectory.get().asFile
        val top = File(git("rev-parse", "--show-toplevel"))
        exec(top, "git", "archive", "--format=zip", "--output=${archive.absolutePath}", commit).requireSuccess("git archive")
        files.sync {
            it.from(archives.zipTree(archive))
            it.into(source)
        }
        archive.delete()

        logger.lifecycle("Building the benchmarks of $commit")
        val copy = source.resolve(root.canonicalFile.relativeTo(top.canonicalFile).path)
        val isWindows = System.getProperty("os.name").startsWith("Windows")
        val wrapper = if (isWindows) listOf("cmd", "/c", "gradlew.bat") else listOf("sh", "./gradlew")
        exec(
            copy,
            *wrapper.toTypedArray(),
            buildTask.get(),
            "--console=plain",
            "-Dorg.gradle.daemon.idletimeout=60000",
            environment = mapOf("ANDROID_HOME" to sdkDirectory.get().asFile.path),
        ).requireSuccess("Building the benchmarks of $commit")
        val relativePath = executable.get().asFile.canonicalFile.relativeTo(root.canonicalFile).path
        copy.resolve(relativePath).copyTo(built)
        source.deleteRecursively()
        return built
    }

    private fun git(vararg arguments: String): String =
        exec(rootDirectory.get().asFile, "git", *arguments).requireSuccess("git ${arguments.joinToString(" ")}").trim()

    private fun Pair<Int, String>.requireSuccess(what: String): String {
        if (first != 0) throw GradleException("$what failed:\n$second")
        return second
    }

    private fun exec(directory: File, vararg command: String, environment: Map<String, String> = emptyMap()): Pair<Int, String> {
        val builder = ProcessBuilder(*command).directory(directory).redirectErrorStream(true)
        builder.environment() += environment
        val process = builder.start()
        process.outputStream.close()
        val output = process.inputStream.bufferedReader().readText()
        return process.waitFor() to output
    }

    private companion object {
        /** Enough for the statistics to tell a real change of a few percent from noise. */
        const val ROUNDS = 10

        fun quote(argument: String) = "'" + argument.replace("'", "'\\''") + "'"

        fun escapeRegex(text: String) = text.replace(Regex("[.\\[\\]{}()*+?^$|\\\\]")) { "\\" + it.value }
    }
}
