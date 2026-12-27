package com.example.myapplication

import android.app.Activity
import android.content.pm.ActivityInfo
import android.graphics.Bitmap
import android.graphics.Color
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.InputDevice
import android.view.MotionEvent
import android.view.PixelCopy
import android.view.View
import androidx.lifecycle.Lifecycle
import androidx.test.espresso.Espresso.onView
import androidx.test.espresso.action.ViewActions.click
import androidx.test.espresso.assertion.ViewAssertions.matches
import androidx.test.espresso.matcher.ViewMatchers.isCompletelyDisplayed
import androidx.test.espresso.matcher.ViewMatchers.isDisplayed
import androidx.test.espresso.matcher.ViewMatchers.isEnabled
import androidx.test.espresso.matcher.ViewMatchers.isNotEnabled
import androidx.test.espresso.matcher.ViewMatchers.withId
import androidx.test.espresso.matcher.ViewMatchers.withText
import androidx.test.ext.junit.rules.ActivityScenarioRule
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import androidx.test.runner.lifecycle.ActivityLifecycleCallback
import androidx.test.runner.lifecycle.ActivityLifecycleMonitorRegistry
import androidx.test.runner.lifecycle.Stage
import com.google.android.material.color.MaterialColors
import com.google.android.material.R as MaterialR
import org.hamcrest.Matchers.not
import org.junit.Rule
import org.junit.Test
import org.junit.rules.ExternalResource
import org.junit.rules.RuleChain
import org.junit.runner.RunWith
import java.lang.reflect.Modifier
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.math.abs
import kotlin.math.roundToInt
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** A position on the screen or in a sample. */
private data class Point(val x: Float, val y: Float)

@RunWith(AndroidJUnit4::class)
class MainActivityTest {
    private val activityRule = ActivityScenarioRule(MainActivity::class.java)

    @get:Rule
    val rules: RuleChain = RuleChain.outerRule(ShowWhenLocked()).around(activityRule)

    private val instrumentation = InstrumentationRegistry.getInstrumentation()

    @Test
    fun recognizesDigits() {
        waitForText(R.id.prompt, "Draw a digit")
        readSamples().forEachIndexed { digit, strokes ->
            onView(withId(R.id.clear)).check(matches(isNotEnabled()))
            draw(strokes)
            waitForText(R.id.digit, "$digit")
            onView(withId(R.id.prompt)).check(matches(not(isDisplayed())))
            onView(withId(R.id.clear)).check(matches(isEnabled())).perform(click())
            waitForText(R.id.digit, "")
            onView(withId(R.id.prompt)).check(matches(isCompletelyDisplayed()))
        }
    }

    @Test
    fun drawsStrokesUntilCleared() {
        waitForText(R.id.prompt, "Draw a digit")
        // To the right and then down, which only looks the same if nothing is flipped or turned.
        draw(listOf(listOf(Point(0f, 0f), Point(1f, 0f), Point(1f, 1f))))
        waitForInk(expected = true)

        activityRule.scenario.moveToState(Lifecycle.State.CREATED)
        activityRule.scenario.moveToState(Lifecycle.State.RESUMED)
        waitForInk(expected = true)

        for (orientation in listOf(
            ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE,
            ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE,
            ActivityInfo.SCREEN_ORIENTATION_PORTRAIT,
        )) {
            rotate(orientation)
            waitForInk(expected = true)
        }

        // PixelCopy can see the new frame while the system is still rotating
        // the input window. Wait for the transition before injecting the tap.
        instrumentation.uiAutomation.waitForIdle(250, 5_000)
        onView(withId(R.id.clear)).check(matches(isEnabled())).perform(click())
        waitForText(R.id.digit, "")
        waitForInk(expected = false)
    }

    // app.cpp registers functions that take a jclass, which is only correct for static methods.
    @Test
    fun nativeMethodsAreStatic() {
        val native = DigitCanvas::class.java.declaredMethods.filter { Modifier.isNative(it.modifiers) }
        assertEquals(6, native.size)
        assertTrue(native.all { Modifier.isStatic(it.modifiers) })
    }

    /** One of each digit, by people whose handwriting the network wasn't trained on. */
    private fun readSamples(): List<List<List<Point>>> {
        val bytes = instrumentation.context.assets.open("digit_samples.bin").use { it.readBytes() }
        val data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        return List(10) {
            val strokes = mutableListOf<MutableList<Point>>()
            repeat(data.getInt()) {
                val start = Point(data.getFloat(), data.getFloat())
                val end = Point(data.getFloat(), data.getFloat())
                // Every stroke starts with a segment of no length.
                if (start == end && strokes.lastOrNull()?.last() != start) strokes += mutableListOf<Point>()
                strokes.last() += end
            }
            repeat(10) { val _ = data.getFloat() } // The scores, which DigitNetwork tests.
            strokes
        }
    }

    /** Touches the screen to draw strokes, scaled to fit in the middle half of the canvas. */
    private fun draw(strokes: List<List<Point>>) {
        val points = strokes.flatten()
        val left = points.minOf { it.x }
        val top = points.minOf { it.y }
        val right = points.maxOf { it.x }
        val bottom = points.maxOf { it.y }
        val location = IntArray(2)
        var middle = Point(0f, 0f)
        var size = 0f
        activityRule.scenario.onActivity {
            val view = it.findViewById<DrawingView>(R.id.drawing)
            view.getLocationOnScreen(location)
            middle = Point(location[0] + view.width / 2f, location[1] + view.height / 2f)
            size = minOf(view.width, view.height) / 2f
        }
        val scale = size / maxOf(right - left, bottom - top)
        for (stroke in strokes) {
            val onScreen = stroke.map {
                Point(
                    middle.x + (it.x - (left + right) / 2) * scale,
                    middle.y + (it.y - (top + bottom) / 2) * scale,
                )
            }
            val start = SystemClock.uptimeMillis()
            touch(MotionEvent.ACTION_DOWN, start, onScreen.first())
            onScreen.drop(1).forEach { touch(MotionEvent.ACTION_MOVE, start, it) }
            touch(MotionEvent.ACTION_UP, start, onScreen.last())
        }
    }

    /** Returns once the screen has turned, which has to be to a different side than it's on now. */
    private fun rotate(orientation: Int) {
        val before = rotation()
        activityRule.scenario.onActivity { it.requestedOrientation = orientation }
        waitUntil { if (rotation() == before) "The screen didn't rotate" else null }
        instrumentation.waitForIdleSync()
    }

    private fun rotation(): Int {
        var rotation = -1
        activityRule.scenario.onActivity { rotation = it.findViewById<View>(R.id.drawing).display?.rotation ?: -1 }
        return rotation
    }

    private fun touch(action: Int, start: Long, point: Point) {
        val event = MotionEvent.obtain(start, SystemClock.uptimeMillis(), action, point.x, point.y, 0)
        event.source = InputDevice.SOURCE_TOUCHSCREEN
        assertTrue(instrumentation.uiAutomation.injectInputEvent(event, true))
        event.recycle()
    }

    /**
     * Checks what is really on the canvas after drawsStrokesUntilCleared's stroke. It takes up the
     * middle half of the shorter side, which is the same size in every orientation.
     */
    private fun waitForInk(expected: Boolean) = waitUntil {
        lateinit var view: DrawingView
        activityRule.scenario.onActivity { view = it.findViewById(R.id.drawing) }
        if (view.width == 0 || !view.holder.surface.isValid) return@waitUntil "no surface yet"
        val bitmap = Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888)
        val done = CountDownLatch(1)
        var result = -1
        PixelCopy.request(view, bitmap, { result = it; done.countDown() }, Handler(Looper.getMainLooper()))
        done.await(5, TimeUnit.SECONDS)
        if (result != PixelCopy.SUCCESS) return@waitUntil "PixelCopy returned $result"

        val ink = MaterialColors.getColor(view, MaterialR.attr.colorOnSurface)
        val background = MaterialColors.getColor(view, MaterialR.attr.colorSurface)
        val quarter = minOf(view.width, view.height) / 4f
        fun problem(x: Float, y: Float, color: Int): String? {
            val actual = bitmap.getPixel(
                (view.width / 2f + x * quarter).roundToInt(),
                (view.height / 2f + y * quarter).roundToInt(),
            )
            val matches = abs(Color.red(actual) - Color.red(color)) <= 2 &&
                abs(Color.green(actual) - Color.green(color)) <= 2 &&
                abs(Color.blue(actual) - Color.blue(color)) <= 2
            return if (matches) null else "($x, $y) is ${Integer.toHexString(actual)}, not ${Integer.toHexString(color)}"
        }
        val onStroke = if (expected) ink else background
        problem(-0.9f, -1f, onStroke) ?: problem(0f, -1f, onStroke) ?: problem(1f, 0f, onStroke)
            ?: problem(1f, 0.9f, onStroke) ?: problem(-1f, 0f, background) ?: problem(0f, 1f, background)
            ?: problem(0f, 0f, background)
    }

    private fun waitForText(id: Int, text: String) = waitUntil {
        try {
            onView(withId(id)).check(matches(withText(text)))
            null
        } catch (e: AssertionError) {
            e.message
        }
    }

    /** Retries until [problem] returns null. */
    private fun waitUntil(problem: () -> String?) {
        val deadline = SystemClock.uptimeMillis() + 5_000
        while (true) {
            val message = problem() ?: return
            if (SystemClock.uptimeMillis() > deadline) throw AssertionError(message)
            SystemClock.sleep(20)
        }
    }
}

/** Turns the screen on and shows activities over the lock screen, so that tests don't need a person. */
private class ShowWhenLocked : ExternalResource() {
    private val callback = ActivityLifecycleCallback { activity: Activity, stage: Stage ->
        if (stage == Stage.PRE_ON_CREATE && Build.VERSION.SDK_INT >= Build.VERSION_CODES.O_MR1) {
            activity.setShowWhenLocked(true)
            activity.setTurnScreenOn(true)
        }
    }

    override fun before() = ActivityLifecycleMonitorRegistry.getInstance().addLifecycleCallback(callback)

    override fun after() = ActivityLifecycleMonitorRegistry.getInstance().removeLifecycleCallback(callback)
}
