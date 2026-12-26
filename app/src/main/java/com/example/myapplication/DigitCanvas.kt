package com.example.myapplication

import android.view.Surface
import androidx.annotation.ColorInt
import androidx.annotation.Keep
import androidx.lifecycle.LiveData
import androidx.lifecycle.MutableLiveData

/**
 * Draws strokes with Vulkan and recognizes the digit they make, on a thread of its own.
 *
 * Positions are in pixels from the middle of the surface, so that a drawing stays in the middle when
 * the surface changes size.
 */
class DigitCanvas : AutoCloseable {
    /** The digit that the strokes look most like, or null if there aren't any. */
    val digit: LiveData<Int?>
        field = MutableLiveData<Int?>(null)

    /** False if this device doesn't have Vulkan 1.3, in which case nothing is drawn. */
    val isSupported: LiveData<Boolean>
        field = MutableLiveData(true)

    private var handle = create(this)

    /** With null, returns once the current surface is no longer in use. */
    fun setSurface(surface: Surface?) {
        if (handle != 0L) setSurface(handle, surface)
    }

    fun setStyle(strokeWidth: Float, @ColorInt background: Int, @ColorInt ink: Int) {
        if (handle != 0L) setStyle(handle, strokeWidth / 2, background, ink)
    }

    fun addSegment(x0: Float, y0: Float, x1: Float, y1: Float) {
        if (handle != 0L) addSegment(handle, x0, y0, x1, y1)
    }

    fun clear() {
        if (handle != 0L) clear(handle)
    }

    override fun close() {
        if (handle != 0L) destroy(handle)
        handle = 0
    }

    // Native code calls these two from the canvas's thread.
    @Keep
    private fun onDigitChanged(digit: Int) = this.digit.postValue(digit.takeIf { it >= 0 })

    @Keep
    private fun onUnsupported() = isSupported.postValue(false)

    // Members of a companion block compile to JVM statics, so native code receives this class
    // rather than an instance of a companion object. app.cpp registers all of these.
    companion {
        private external fun create(listener: DigitCanvas): Long
        private external fun destroy(handle: Long)
        private external fun setSurface(handle: Long, surface: Surface?)
        private external fun setStyle(handle: Long, radius: Float, background: Int, ink: Int)
        private external fun addSegment(handle: Long, x0: Float, y0: Float, x1: Float, y1: Float)
        private external fun clear(handle: Long)
    }

    // Companion blocks can't have initializers, so loading the library stays in the companion
    // object. Both are initialized with the class, before any native method can be called.
    companion object {
        init {
            System.loadLibrary("app")
        }
    }
}
