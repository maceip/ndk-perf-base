package io.github.maceip.nativechecks

import groovy.json.JsonSlurper
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.sqrt

/** Times of each benchmark in nanoseconds, by name. */
internal typealias Times = Map<String, List<Double>>

/** Reads the JSON that Google Benchmark writes, leaving out benchmarks that were skipped or failed. */
internal fun parseBenchmarks(json: String): Map<String, Double> {
    val benchmarks = (JsonSlurper().parseText(json) as Map<*, *>)["benchmarks"] as List<*>
    return benchmarks.map { it as Map<*, *> }
        .filter { it["run_type"] != "aggregate" && it["error_occurred"] != true && it["skipped"] != true }
        .associate {
            val name = it["name"] as String
            // The same choice that Google Benchmark makes when it decides how long to run.
            val time = if (name.contains("/real_time") || name.contains("/manual_time")) "real_time" else "cpu_time"
            val unit = when (it["time_unit"]) {
                "s" -> 1e9
                "ms" -> 1e6
                "us" -> 1e3
                else -> 1.0
            }
            name to (it[time] as Number).toDouble() * unit
        }
}

internal class Comparison(val name: String, before: List<Double>, after: List<Double>) {
    val before = median(before)
    val after = median(after)
    val changePercent = (this.after / this.before - 1) * 100
    private val probability = probabilityOfNoDifference(before, after)

    /** Whether this is a real difference of more than [percent], in either direction. */
    fun isChange(percent: Int): Boolean = abs(changePercent) > percent && probability < 0.01
}

internal fun median(values: List<Double>): Double {
    val sorted = values.sorted()
    return (sorted[(sorted.size - 1) / 2] + sorted[sorted.size / 2]) / 2
}

/**
 * The Mann-Whitney U test: how likely it is to see samples this different if the code is equally
 * fast. It only looks at the order of the times, so a few very slow runs don't throw it off.
 */
internal fun probabilityOfNoDifference(a: List<Double>, b: List<Double>): Double {
    val wins = a.sumOf { x -> b.sumOf { y -> if (x > y) 1.0 else if (x == y) 0.5 else 0.0 } }
    val n = (a.size + b.size).toDouble()
    val ties = (a + b).groupingBy { it }.eachCount().values.sumOf { it.toDouble() * it * it - it }
    val deviation = sqrt(a.size * b.size / 12.0 * (n + 1 - ties / (n * (n - 1))))
    if (deviation == 0.0) return 1.0
    val z = (abs(wins - a.size * b.size / 2.0) - 0.5).coerceAtLeast(0.0) / deviation
    return 2 * upperTail(z)
}

/** The chance of a normally distributed value above [z], from Abramowitz and Stegun 26.2.17. */
private fun upperTail(z: Double): Double {
    val t = 1 / (1 + 0.2316419 * z)
    val polynomial = t * (0.319381530 + t * (-0.356563782 + t * (1.781477937 + t * (-1.821255978 + t * 1.330274429))))
    return exp(-z * z / 2) / sqrt(2 * Math.PI) * polynomial
}

internal fun formatTime(nanoseconds: Double): String = when {
    nanoseconds < 1e3 -> "%.1f ns".format(nanoseconds)
    nanoseconds < 1e6 -> "%.1f µs".format(nanoseconds / 1e3)
    else -> "%.1f ms".format(nanoseconds / 1e6)
}
