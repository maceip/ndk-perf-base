package io.github.maceip.guestruntime

import android.content.Intent
import android.graphics.Color
import android.os.Build
import android.os.ParcelFileDescriptor
import android.system.Os
import android.system.OsConstants
import android.util.Log
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import java.io.File
import java.io.IOException
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread
import kotlin.system.measureNanoTime
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class GuestRuntimeTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val context = instrumentation.targetContext
    private val libraries = context.applicationInfo.nativeLibraryDir
    private val program = "$libraries/libguest_program.so"
    private val preload = "$libraries/libwarm_start.so"
    private val loader = "/system/bin/linker64"

    private class Pipe {
        private val ends = ParcelFileDescriptor.createPipe()
        val read = ends[0]
        val write = ends[1]

        fun readAll(): String {
            write.close()
            return ParcelFileDescriptor.AutoCloseInputStream(read).bufferedReader().readText()
        }
    }

    private fun shell(command: String): String =
        ParcelFileDescriptor.AutoCloseInputStream(instrumentation.uiAutomation.executeShellCommand(command))
            .bufferedReader().readText()

    private fun median(count: Int, action: () -> Unit) =
        List(count) { measureNanoTime(action) / 1e6 }.sorted()[count / 2]

    private inline fun <T> withWarmProgram(vararg command: String, action: (Long) -> T): T {
        val handle = Native.warmCreate(arrayOf(*command), arrayOf("UNUSED=1"), preload)
        try {
            return action(handle)
        } finally {
            Native.warmDestroy(handle)
        }
    }

    private fun run(program: Long, vararg arguments: String): Int {
        val (started) = Native.warmStart(program, arrayOf("program", *arguments), arrayOf(), 0, 1, 2)
        return Native.warmWait(started)
    }

    @Test
    fun warmProgramGetsWhatItIsStartedWith() {
        for (command in listOf(arrayOf(program), arrayOf(loader, program))) {
            withWarmProgram(*command) { handle ->
                val output = Pipe()
                val error = Pipe()
                val long = "x".repeat(100_000)
                val (started, pid) = Native.warmStart(
                    handle, arrayOf("name", "two words", "", long), arrayOf("A=1", "B="), 0, output.write.fd, error.write.fd,
                )
                assertTrue(pid > 0)
                assertEquals(
                    listOf(
                        "directory ${Os.readlink("/proc/self/cwd")}",
                        "page size ${Os.sysconf(OsConstants._SC_PAGESIZE)}",
                        "argument name", "argument two words", "argument ", "argument $long",
                        "variable A=1", "variable B=",
                    ),
                    output.readAll().trim('\n').lines(),
                )
                assertEquals("an error\n", error.readAll())
                assertEquals(4 shl 8, Native.warmWait(started))
            }
        }
    }

    @Test
    fun warmProgramCanLoadLibraries() {
        for (command in listOf(arrayOf(program), arrayOf(loader, program))) {
            withWarmProgram(*command) { handle ->
                assertEquals(0, run(handle, "load"))
                val output = Pipe()
                val (started) = Native.warmStart(handle, arrayOf("/some/name", "name"), arrayOf(), 0, output.write.fd, 2)
                assertEquals("name\n", output.readAll())
                assertEquals(0, Native.warmWait(started))
            }
        }
    }

    @Test
    fun warmProgramReportsHowItEnded() {
        withWarmProgram(program) { handle ->
            assertEquals(0, run(handle, "quiet"))
            assertEquals(OsConstants.SIGKILL, run(handle, "crash"))
            val (started, pid) = Native.warmStart(handle, arrayOf("name", "wait"), arrayOf(), 0, 1, 2)
            Os.kill(pid, OsConstants.SIGTERM)
            assertEquals(OsConstants.SIGTERM, Native.warmWait(started))
            assertEquals(0, run(handle, "quiet"), "It still works after that")
        }
    }

    @Test
    fun warmProgramRunsManyCopiesAtOnce() {
        withWarmProgram(program) { handle ->
            val threads = List(8) { index ->
                thread(start = false) {
                    repeat(20) { round ->
                        val input = Pipe()
                        val output = Pipe()
                        val (started) = Native.warmStart(handle, arrayOf("name", "copy"), arrayOf(), input.read.fd, output.write.fd, 2)
                        val text = "$index $round"
                        ParcelFileDescriptor.AutoCloseOutputStream(input.write).use { it.write(text.toByteArray()) }
                        input.read.close()
                        if (output.readAll() != text || Native.warmWait(started) != 0) error("Wrong output")
                    }
                }.also {
                    it.setUncaughtExceptionHandler { _, e -> failure = e }
                    it.start()
                }
            }
            threads.forEach { it.join() }
            failure?.let { throw it }
        }
    }

    @Volatile
    private var failure: Throwable? = null

    @Test
    fun warmProgramFailsClearly() {
        assertFailsWith<IOException> { Native.warmCreate(arrayOf("/missing"), arrayOf(), preload) }
        assertFailsWith<IOException> { Native.warmCreate(arrayOf(program), arrayOf(), "/missing") }
        assertFailsWith<IOException>("Copies wouldn't have the library's thread") {
            Native.warmCreate(arrayOf(program), arrayOf("LD_PRELOAD=$libraries/libstarts_a_thread.so"), preload)
        }
        withWarmProgram(program) { handle ->
            assertFailsWith<IOException> { run(handle, "x".repeat(2_000_000)) }
            assertFailsWith<IOException> { run(handle, *Array(9000) { "x" }) }
            assertEquals(0, run(handle, "quiet"))
        }
    }

    @Test
    fun warmProgramStartsFaster() {
        withWarmProgram(program) { handle ->
            val warm = median(50) { run(handle, "quiet") }
            val normal = median(50) { ProcessBuilder(program, "quiet").start().waitFor() }
            Log.i(TAG, "Program start: %.1f ms instead of %.1f ms".format(warm, normal))
            assertTrue(warm < normal, "$warm ms instead of $normal ms")
        }
    }

    @Test
    fun coreShareSpeedsUpCalls() {
        val process = ProcessBuilder("$libraries/libcore_share_bench.so", "0.6", "3", "0", "05").redirectErrorStream(true).start()
        val lines = process.inputStream.bufferedReader().readLines()
        lines.forEach { Log.i(TAG, it) }
        assumeTrue("This kernel has no user notifications", lines.none { it.startsWith("No user") })
        assertEquals(0, process.waitFor())
        for (line in lines.drop(1)) {
            val (scheduler, _, _, shared) = line.drop(32).trim().split(Regex(" +")).take(4).map { it.toDouble() }
            assertTrue(shared > scheduler, line)
        }
    }

    @Test
    fun guestHintsFindTheThreadThatWorks() {
        assumeTrue(Build.VERSION.SDK_INT >= 33)
        val process = ProcessBuilder(program, "spin").start()
        try {
            val worker = process.inputStream.bufferedReader().readLine().toInt()
            val pid = tgidOf(worker)
            Thread.sleep(100)
            val hints = Native.hintsCreate(pid, 8_000_000)
            // The first choice is from the time since the threads started, later ones from recent work.
            repeat(150) {
                assertTrue(Native.hintsReport(hints, 4_000_000))
                Thread.sleep(8)
            }
            assertContentEquals(intArrayOf(worker), Native.hintsThreads(hints))
            val sessions = shell("dumpsys performance_hint")
            assertContains(sessions, worker.toString())
            Native.hintsDestroy(hints)
        } finally {
            process.destroyForcibly()
        }
        assertFailsWith<IOException>("It isn't one of ours") { Native.hintsCreate(1, 8_000_000) }
    }

    private fun tgidOf(thread: Int) =
        File("/proc/$thread/status").readLines().first { it.startsWith("Tgid:") }.substringAfter(":").trim().toInt()

    private fun startGuest(vararg command: String, output: Pipe, error: Pipe = output): GuestProcess =
        ParcelFileDescriptor.open(File("/dev/null"), ParcelFileDescriptor.MODE_READ_ONLY).use {
            GuestProcess.start(context, listOf(*command), mapOf("A" to "1"), context.filesDir, it, output.write, error.write)
        }

    @Test
    fun guestProcessRunsPrograms() {
        for (command in listOf(arrayOf(program), arrayOf(loader, program))) {
            val output = Pipe()
            val error = Pipe()
            val process = startGuest(*command, "two words", output = output, error = error)
            assertEquals("an error\n", error.readAll())
            assertEquals(
                listOf(
                    "directory ${context.filesDir.canonicalPath}",
                    "page size ${Os.sysconf(OsConstants._SC_PAGESIZE)}",
                    "argument $program", "argument two words", "variable A=1",
                ),
                output.readAll().trim('\n').lines(),
            )
            assertEquals(2, process.waitFor())
            assertFalse(process.isAlive)
        }
        val output = Pipe()
        assertEquals(127, startGuest("/missing", output = output).waitFor())
        assertContains(output.readAll(), "No such file")
    }

    @Test
    fun guestProcessReportsEveryStatus() {
        // The program returns how many arguments it has.
        val expected = List(20) { 1 + it % 7 }
        val statuses = expected.map { count ->
            startGuest(program, *Array(count - 1) { "x" }, output = Pipe()).waitFor()
        }
        assertEquals(expected, statuses)
    }

    @Test
    fun guestProcessOnlyRunsTheProgram() {
        val output = Pipe()
        val process = startGuest(program, "blink", output = output)
        try {
            ParcelFileDescriptor.AutoCloseInputStream(output.read).bufferedReader().readLine()
            val others = File("/proc/${process.pid}/task").list()!!.map { it.toInt() } - process.pid
            assertTrue(others.isNotEmpty())
            for (thread in others) {
                val status = File("/proc/${process.pid}/task/$thread/status").readLines()
                    .associate { it.substringBefore(":") to it.substringAfter(":").trim() }
                assertEquals("S (sleeping)", status["State"], status["Name"])
                // All signals but the two that can't be blocked.
                assertEquals("fffffffffffbfeff", status["SigBlk"], status["Name"])
            }
        } finally {
            process.destroy()
        }
    }

    @Test
    fun guestProcessIsNotAChildProcess() {
        val child = ProcessBuilder(program, "blink").start()
        val output = Pipe()
        val guests = List(GuestProcess.maxCount) { startGuest(program, "blink", output = output) }
        try {
            assertFailsWith<IOException> { startGuest(program, output = output) }
            val childPid = tgidOf(child.inputStream.bufferedReader().readLine().toInt())
            // Android only looks for child processes from time to time.
            var counted = emptyList<Int>()
            // Android also cleans up the memory of its own runtime after about 20 seconds.
            val soonest = System.nanoTime() + TimeUnit.SECONDS.toNanos(40)
            val end = System.nanoTime() + TimeUnit.MINUTES.toNanos(6)
            while (System.nanoTime() < soonest || childPid !in counted && System.nanoTime() < end) {
                Thread.sleep(1000)
                counted = Regex("""PhantomProcessRecord \{\w+ (\d+):""")
                    .findAll(shell("dumpsys activity processes")).map { it.groupValues[1].toInt() }.toList()
            }
            assertContains(counted, childPid)
            assertEquals(emptySet(), guests.map { it.pid }.toSet() intersect counted.toSet())
            assertTrue(guests.all { it.isAlive })
        } finally {
            child.destroyForcibly()
            guests.forEach { it.destroy() }
        }
        guests.forEach { assertEquals(128 + OsConstants.SIGKILL, it.waitFor()) }
        val again = Pipe()
        assertEquals(0, startGuest(program, "quiet", output = again).waitFor(), "The slots are free again")
    }

    @Test
    fun framesAppearWithoutCopies() {
        val activity = instrumentation.startActivitySync(
            Intent(context, FramesActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
        ) as FramesActivity
        val holder = activity.surface.get(10, TimeUnit.SECONDS)
        val size = holder.surfaceFrame
        val count = 3
        val queue = Native.framesCreate(holder.surface, size.width(), size.height(), count)
        val input = Pipe()
        val output = Pipe()
        val bytes = Native.framesStride(queue) * size.height()
        val guest = Native.framesStartGuest(queue, count, arrayOf(program, "draw", bytes.toString()), input.read.fd, output.write.fd)
        val requests = ParcelFileDescriptor.AutoCloseOutputStream(input.write).bufferedWriter()
        val replies = ParcelFileDescriptor.AutoCloseInputStream(output.read).bufferedReader()

        fun show(color: Int): Int {
            val frame = Native.framesAcquire(queue, 1000)
            assertTrue(frame >= 0, "No frame is free")
            // The guest writes red first, and Color has blue first.
            val pixel = 0xff000000.toInt() or (Color.blue(color) shl 16) or (Color.green(color) shl 8) or Color.red(color)
            requests.write("$frame ${pixel.toUInt().toString(16)}\n")
            requests.flush()
            assertTrue(replies.readLine().toInt() >= 0)
            Native.framesShow(queue, frame)
            return frame
        }

        val used = mutableSetOf<Int>()
        for (color in listOf(0xffcc3300.toInt(), 0xff0033cc.toInt(), 0xff33cc00.toInt(), 0xffcccc00.toInt())) {
            repeat(5) { used += show(color) }
            Thread.sleep(200)
            val screenshot = instrumentation.uiAutomation.takeScreenshot()
            for ((x, y) in listOf(0.5 to 0.5, 0.1 to 0.2, 0.9 to 0.8)) {
                val shown = screenshot.getPixel((x * screenshot.width).toInt(), (y * screenshot.height).toInt())
                for (channel in listOf<(Int) -> Int>(Color::red, Color::green, Color::blue)) {
                    assertTrue(kotlin.math.abs(channel(shown) - channel(color)) < 24, "%08x instead of %08x".format(shown, color))
                }
            }
        }
        assertTrue(used.size > 1, "Frames that are on the screen aren't given out")

        val times = List(120) { measureNanoTime { show(0xff202020.toInt() + it) } / 1e6 }.sorted()
        Log.i(TAG, "Frames of ${size.width()}x${size.height()}: ${"%.1f".format(times[60])} ms each, with drawing")
        requests.close()
        assertEquals(0, Native.waitFor(guest))
        Native.framesDestroy(queue)
        instrumentation.runOnMainSync { activity.finish() }
    }

    private companion object {
        const val TAG = "GuestRuntimeTest"
    }
}
