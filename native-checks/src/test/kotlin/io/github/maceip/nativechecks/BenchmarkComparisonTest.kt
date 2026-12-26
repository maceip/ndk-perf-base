package io.github.maceip.nativechecks

import java.util.Random
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class BenchmarkComparisonTest {
    private fun times(random: Random, mean: Double) = List(10) { mean * (1 + 0.02 * random.nextGaussian()) }

    @Test
    fun findsRealChanges() {
        val random = Random(1)
        assertTrue(Comparison("slower", times(random, 100.0), times(random, 110.0)).isChange(5))
        assertTrue(Comparison("faster", times(random, 100.0), times(random, 90.0)).isChange(5))
    }

    @Test
    fun ignoresSmallOrUncertainChanges() {
        val random = Random(1)
        assertFalse(Comparison("2% slower", times(random, 100.0), times(random, 102.0)).isChange(5))
        val noisy = Comparison("noise", List(10) { if (it < 6) 100.0 else 200.0 }, List(10) { if (it < 4) 100.0 else 200.0 })
        assertTrue(noisy.changePercent > 5)
        assertFalse(noisy.isChange(5))
    }

    // From SciPy 1.17.1: mannwhitneyu(a, b, method="asymptotic", use_continuity=True).
    @Test
    fun matchesKnownProbabilities() {
        fun range(from: Int) = List(10) { (from + it).toDouble() }
        assertEquals(0.00507539, probabilityOfNoDifference(range(1), range(6)), 1e-6)
        assertEquals(0.000182672, probabilityOfNoDifference(range(1), range(11)), 1e-6)
        val ties = List(10) { (it / 2).toDouble() }
        assertEquals(0.0158562, probabilityOfNoDifference(ties, ties.map { it + 2 }), 1e-6)
        assertEquals(1.0, probabilityOfNoDifference(range(1), range(1)), 0.001)
        assertEquals(1.0, probabilityOfNoDifference(List(10) { 1.0 }, List(10) { 1.0 }))
    }

    @Test
    fun parsesGoogleBenchmark() {
        val json = """
            {"context": {}, "benchmarks": [
              {"name": "a/8", "run_type": "iteration", "real_time": 3.0, "cpu_time": 2.0, "time_unit": "ns"},
              {"name": "b/manual_time", "run_type": "iteration", "real_time": 3.0, "cpu_time": 2.0, "time_unit": "ms"},
              {"name": "a_mean", "run_type": "aggregate", "real_time": 3.0, "cpu_time": 2.0, "time_unit": "ns"},
              {"name": "c", "run_type": "iteration", "skipped": true, "skip_message": "no SME2"},
              {"name": "d", "run_type": "iteration", "error_occurred": true, "error_message": "broken"}
            ]}
        """
        assertEquals(mapOf("a/8" to 2.0, "b/manual_time" to 3e6), parseBenchmarks(json))
    }
}
