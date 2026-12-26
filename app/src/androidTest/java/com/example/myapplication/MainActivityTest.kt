package com.example.myapplication

import androidx.test.espresso.Espresso.onView
import androidx.test.espresso.assertion.ViewAssertions.matches
import androidx.test.espresso.matcher.ViewMatchers.isCompletelyDisplayed
import androidx.test.espresso.matcher.ViewMatchers.withId
import androidx.test.espresso.matcher.ViewMatchers.withText
import androidx.test.ext.junit.rules.ActivityScenarioRule
import androidx.test.ext.junit.runners.AndroidJUnit4
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import java.lang.reflect.Modifier
import kotlin.test.assertTrue

@RunWith(AndroidJUnit4::class)
class MainActivityTest {
    @get:Rule
    val activityRule = ActivityScenarioRule(MainActivity::class.java)

    @Test
    fun displaysTextFromNativeCode() {
        onView(withId(R.id.sample_text))
            .check(matches(isCompletelyDisplayed()))
            .check(matches(withText("Hello from C++")))
    }

    // app.cpp registers a function that takes a jclass, which is only correct for a static method.
    @Test
    fun nativeMethodIsStatic() {
        val method = MainActivity::class.java.getDeclaredMethod("stringFromJNI")
        assertTrue(Modifier.isStatic(method.modifiers) && Modifier.isNative(method.modifiers))
    }
}
