package com.example.myapplication

import org.junit.Test
import kotlin.contracts.ExperimentalContracts
import kotlin.contracts.InvocationKind
import kotlin.contracts.contract
import kotlin.test.assertEquals
import kotlin.test.assertTrue

// Exercises the language features added since Kotlin 1.6 that are useful in this project, including
// every one that app/build.gradle.kts turns on with a flag. The flagged ones can still change or
// disappear between compiler releases, so an upgrade that breaks one fails here first.

private enum class Abi { Arm64, Arm32, X64, X86 }

private sealed interface Run {
    data object Skipped : Run
    data class Finished(val abi: Abi, val millis: Int) : Run
}

// Full value class: several fields, equality by value and no identity.
private value class Version(val major: Int, val minor: Int) {
    companion {
        val Zero: Version = Version(0, 0)
    }
}

// Companion extension: Version.Latest works without Version declaring a companion object.
private companion val Version.Latest: Version get() = Version(31, 0)

// Rich errors: failures are part of the return type and `when` over them is exhaustive.
private error object EmptyVersion
private error class MalformedVersion(val text: String)

private fun parseVersion(text: String): Version | EmptyVersion | MalformedVersion {
    if (text.isEmpty()) return EmptyVersion
    val parts = text.split('.').map { it.toIntOrNull() ?: return MalformedVersion(text) }
    return if (parts.size == 2) Version(parts[0], parts[1]) else MalformedVersion(text)
}

private class Samples(vararg val nanos: Long) {
    companion object {
        // Lets a collection literal build this type.
        operator fun of(vararg nanos: Long) = Samples(*nanos)
    }
}

// Explicit backing field: read-only to callers, mutable inside the class, with no `_lines` twin.
private class Log {
    val lines: List<String>
        field = mutableListOf()

    fun add(line: String) {
        lines += line
    }
}

private class Tag(val name: String)

context(log: Log, tag: Tag)
private fun record(message: String) = log.add("${tag.name}: $message")

@JvmName("unitOfMillis")
private fun unitOf(time: () -> Int): String = "ms"

@JvmName("unitOfNanos")
private fun unitOf(time: () -> Long): String = "ns"

class LanguageFeaturesTest {

    // Nested type alias.
    private typealias Timings = Map<Abi, Int>

    @Test
    fun companionBlocksAndExtensions() {
        assertEquals(Version(0, 0), Version.Zero)
        assertEquals(Version(31, 0), Version.Latest)
    }

    @Test
    fun richErrors() {
        fun describe(text: String): String = when (val version = parseVersion(text)) {
            is Version -> "r${version.major}"
            is EmptyVersion -> "empty"
            is MalformedVersion -> "malformed ${version.text}"
        }

        assertEquals("r31", describe("31.0"))
        assertEquals("empty", describe(""))
        assertEquals("malformed 31.x", describe("31.x"))
    }

    @Test
    fun collectionLiterals() {
        val abis: Set<Abi> = [Abi.Arm64, Abi.X64]
        val samples: Samples = [3L, 1L, 2L]

        assertEquals(setOf(Abi.Arm64, Abi.X64), abis)
        assertEquals(6L, samples.nanos.sum())
    }

    @Test
    fun nameBasedDestructuring() {
        // Matched by property name, so the order doesn't matter.
        val (millis, abi) = Run.Finished(Abi.Arm64, millis = 12)
        // Square brackets destructure by position.
        val [first, second] = "app" to "app_tests"

        assertEquals(12, millis)
        assertEquals(Abi.Arm64, abi)
        assertEquals("app/app_tests", "$first/$second")
    }

    @Test
    fun guardsAndContextSensitiveResolution() {
        fun describe(run: Run): String = when (run) {
            is Skipped -> "skipped"
            is Finished if run.millis > 100 -> "slow"
            is Finished -> "ok"
        }

        // The expected type is known, so the enum name isn't needed.
        assertEquals("ok", describe(Run.Finished(Arm64, millis = 12)))
        assertEquals("slow", describe(Run.Finished(X86, millis = 200)))
        assertEquals("skipped", describe(Run.Skipped))
    }

    @Test
    fun dataFlowBasedExhaustiveness() {
        fun width(abi: Abi): Int {
            if (abi == Abi.Arm64 || abi == Abi.X64) return 8
            // The 64-bit entries are already ruled out, so no branch or else is needed for them.
            return when (abi) {
                Abi.Arm32, Abi.X86 -> 4
            }
        }

        assertEquals([8, 4, 8, 4], Abi.entries.map(::width))
    }

    @Test
    fun contextParametersAndExplicitBackingFields() {
        val log = Log()

        context(log, Tag("scope")) { record("implicit") }
        record("named", log = log, tag = Tag("call"))

        assertEquals(["scope: implicit", "call: named"], log.lines)
    }

    @Test
    fun callableReferencesToContextualFunctions() {
        val log = Log()

        context(log, Tag("ref")) { ["a", "b"].forEach(::record) }

        assertEquals(["ref: a", "ref: b"], log.lines)
    }

    @Test
    fun nonLocalBreakAndContinue() {
        val seen = mutableListOf<Int>()
        for (n in 1..<10) {
            n.let {
                if (it % 2 == 0) continue
                if (it > 5) break
                seen += it
            }
        }

        assertEquals([1, 3, 5], seen)
    }

    @Test
    fun eagerLambdaAnalysis() {
        // The overload is chosen by what the lambda returns.
        assertEquals("ms", unitOf { 12 })
        assertEquals("ns", unitOf { 12L })
    }

    @Test
    fun typeAliases() {
        typealias Row = Pair<Abi, Int>

        val rows: List<Row> = [Row(Abi.Arm64, 3), Row(Abi.X86, 9)]
        val timings: Timings = rows.toMap()

        assertEquals(9, timings[Abi.X86])
    }

    @Test
    fun multiDollarInterpolation() {
        val abi = "arm64-v8a"

        assertEquals("\${ORIGIN}/arm64-v8a", $$"${ORIGIN}/$$abi")
    }

    @Test
    fun compileTimeConstants() {
        assertEquals("ARM64", ARM64_LABEL)
    }

    @Test
    fun definitelyNonNullTypes() {
        fun <T> T.orElse(default: T & Any): T & Any = this ?: default

        assertEquals("fallback", null.orElse("fallback"))
    }

    @Test
    fun returnValueContracts() {
        var calls = 0

        // measured() declares that it returns the lambda's result, so dropping a Unit is fine here
        // while dropping a real value would be a warning.
        measured { calls++ }
        val doubled = measured { calls * 2 }

        assertTrue(calls == 1 && doubled == 2)
    }

    private companion object {
        const val ARM64_LABEL = "Arm64".uppercase()

        @OptIn(ExperimentalContracts::class)
        inline fun <R> measured(block: () -> R): R {
            contract {
                callsInPlace(block, InvocationKind.EXACTLY_ONCE)
                returnsResultOf(block)
            }
            return block()
        }
    }
}
