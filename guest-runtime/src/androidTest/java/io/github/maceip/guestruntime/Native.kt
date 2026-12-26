package io.github.maceip.guestruntime

import android.view.Surface

/** The C functions, see guest_runtime_tests.c. */
internal object Native {
    init {
        System.loadLibrary("guest_runtime_tests")
    }

    @JvmStatic external fun warmCreate(command: Array<String>, environment: Array<String>, preload: String): Long
    @JvmStatic external fun warmStart(program: Long, command: Array<String>, environment: Array<String>, input: Int, output: Int, error: Int): IntArray
    @JvmStatic external fun warmWait(started: Int): Int
    @JvmStatic external fun warmDestroy(program: Long)

    @JvmStatic external fun hintsCreate(process: Int, target: Long): Long
    @JvmStatic external fun hintsReport(hints: Long, actual: Long): Boolean
    @JvmStatic external fun hintsThreads(hints: Long): IntArray
    @JvmStatic external fun hintsDestroy(hints: Long)

    @JvmStatic external fun framesCreate(surface: Surface, width: Int, height: Int, count: Int): Long
    @JvmStatic external fun framesStartGuest(queue: Long, count: Int, command: Array<String>, input: Int, output: Int): Int
    @JvmStatic external fun framesStride(queue: Long): Int
    @JvmStatic external fun framesAcquire(queue: Long, timeout: Int): Int
    @JvmStatic external fun framesShow(queue: Long, frame: Int)
    @JvmStatic external fun framesDestroy(queue: Long)

    @JvmStatic external fun waitFor(process: Int): Int
}
