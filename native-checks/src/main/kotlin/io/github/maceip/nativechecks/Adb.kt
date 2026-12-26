package io.github.maceip.nativechecks

import org.gradle.api.GradleException
import java.io.File
import java.util.concurrent.TimeUnit

/** Talks to one device. */
internal class Adb private constructor(private val executable: File, val serial: String) {
    fun shell(command: String): String = run(executable, "-s", serial, "shell", command)

    fun push(file: File, path: String) {
        run(executable, "-s", serial, "push", file.path, path)
    }

    fun start(vararg arguments: String, output: File): Process =
        ProcessBuilder(executable.path, "-s", serial, *arguments)
            .redirectErrorStream(true).redirectOutput(output).start()

    val isEmulator: Boolean
        get() = shell("getprop ro.boot.qemu; getprop ro.kernel.qemu").lines().any { it.trim() == "1" }

    companion object {
        /** Uses the device in ANDROID_SERIAL, or else the only one that is connected. */
        fun connect(executable: File, serial: String?): Adb {
            val connected = run(executable, "devices").lines().drop(1)
                .mapNotNull { line -> line.split('\t').takeIf { it.size == 2 && it[1].trim() == "device" }?.first() }
            return when {
                serial in connected -> Adb(executable, serial!!)
                serial != null -> throw GradleException("The device in ANDROID_SERIAL, $serial, isn't connected.")
                connected.isEmpty() -> throw GradleException("This check needs a phone. Connect one with USB debugging on.")
                connected.size > 1 -> throw GradleException(
                    "Set ANDROID_SERIAL to choose one of these devices: ${connected.joinToString()}",
                )
                else -> Adb(executable, connected.single())
            }
        }

        private fun run(executable: File, vararg arguments: String): String {
            val process = ProcessBuilder(executable.path, *arguments).redirectErrorStream(true).start()
            process.outputStream.close()
            val output = process.inputStream.bufferedReader().readText()
            if (!process.waitFor(10, TimeUnit.SECONDS) || process.exitValue() != 0) {
                throw GradleException("adb ${arguments.joinToString(" ")} failed:\n$output")
            }
            return output
        }
    }
}
